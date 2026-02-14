//===----------------------------------------------------------------------===//
// Memory Access Optimizer Pass
//===----------------------------------------------------------------------===//
//
// Optimizes memory access patterns for better cache behavior:
//
// 1. Hoists loop-invariant loads out of loops
// 2. Identifies reduction patterns and marks them for vectorization
// 3. Detects strided access patterns
// 4. Promotes memory to registers where profitable
//
//===----------------------------------------------------------------------===//

#include "CloveOpt.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/ADT/Statistic.h"
#include "llvm/Analysis/AliasAnalysis.h"
#include "llvm/Analysis/LoopInfo.h"
#include "llvm/Analysis/ScalarEvolution.h"
#include "llvm/Analysis/ScalarEvolutionExpressions.h"
#include "llvm/IR/Dominators.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/Metadata.h"
#include "llvm/Support/Debug.h"
#include "llvm/Transforms/Utils/LoopUtils.h"

#define DEBUG_TYPE "clove-memory-opt"

using namespace llvm;

STATISTIC(NumHoisted, "Number of loads hoisted");
STATISTIC(NumReductions, "Number of reductions identified");
STATISTIC(NumPromoted, "Number of memory locations promoted to registers");

namespace clove {

namespace {

//===----------------------------------------------------------------------===//
// Load Hoisting
//===----------------------------------------------------------------------===//

/// Hoist loop-invariant loads to preheader
bool hoistInvariantLoads(Loop *L, AliasAnalysis &AA, DominatorTree &DT,
                          LoopInfo &LI) {
    BasicBlock *Preheader = L->getLoopPreheader();
    if (!Preheader)
        return false;

    SmallVector<LoadInst *, 8> ToHoist;

    for (auto *BB : L->blocks()) {
        for (auto &I : *BB) {
            auto *LI_inst = dyn_cast<LoadInst>(&I);
            if (!LI_inst)
                continue;

            // Check if load is invariant
            if (!L->isLoopInvariant(LI_inst->getPointerOperand()))
                continue;

            // Check if any store in the loop may alias this load
            bool MayAlias = false;
            for (auto *BB2 : L->blocks()) {
                for (auto &I2 : *BB2) {
                    if (auto *SI = dyn_cast<StoreInst>(&I2)) {
                        if (!AA.isNoAlias(
                                MemoryLocation::get(LI_inst),
                                MemoryLocation::get(SI))) {
                            MayAlias = true;
                            break;
                        }
                    }
                }
                if (MayAlias)
                    break;
            }

            if (!MayAlias) {
                ToHoist.push_back(LI_inst);
            }
        }
    }

    // Hoist the loads
    Instruction *InsertPt = Preheader->getTerminator();
    for (auto *LI_inst : ToHoist) {
        LI_inst->moveBefore(InsertPt);
        ++NumHoisted;
        LLVM_DEBUG(dbgs() << "Hoisted: " << *LI_inst << "\n");
    }

    return !ToHoist.empty();
}

//===----------------------------------------------------------------------===//
// Reduction Detection
//===----------------------------------------------------------------------===//

enum class ReductionKind {
    None,
    Add,
    Mul,
    Min,
    Max,
    And,
    Or,
    Xor,
    FAdd,
    FMul,
    FMin,
    FMax
};

/// Detect reduction patterns in a loop
struct ReductionInfo {
    PHINode *Phi;
    Instruction *Reducer;
    ReductionKind Kind;
    Value *InitialValue;
};

ReductionKind getReductionKind(unsigned Opcode, Type *Ty) {
    bool IsFP = Ty->isFloatingPointTy();

    switch (Opcode) {
    case Instruction::Add:
        return ReductionKind::Add;
    case Instruction::Mul:
        return ReductionKind::Mul;
    case Instruction::And:
        return ReductionKind::And;
    case Instruction::Or:
        return ReductionKind::Or;
    case Instruction::Xor:
        return ReductionKind::Xor;
    case Instruction::FAdd:
        return ReductionKind::FAdd;
    case Instruction::FMul:
        return ReductionKind::FMul;
    default:
        return ReductionKind::None;
    }
}

std::optional<ReductionInfo> detectReduction(PHINode *Phi, Loop *L) {
    // Reduction pattern:
    // phi = phi [init, preheader], [reducer, latch]
    // ... = load array[i]
    // reducer = op phi, loaded_value
    // store reducer, result

    if (Phi->getNumIncomingValues() != 2)
        return std::nullopt;

    BasicBlock *Preheader = L->getLoopPreheader();
    BasicBlock *Latch = L->getLoopLatch();
    if (!Preheader || !Latch)
        return std::nullopt;

    // Find initial value and loop value
    Value *Init = nullptr;
    Value *LoopVal = nullptr;

    for (unsigned i = 0; i < 2; i++) {
        if (Phi->getIncomingBlock(i) == Preheader)
            Init = Phi->getIncomingValue(i);
        else if (L->contains(Phi->getIncomingBlock(i)))
            LoopVal = Phi->getIncomingValue(i);
    }

    if (!Init || !LoopVal)
        return std::nullopt;

    // LoopVal should be a binary op using Phi
    auto *BinOp = dyn_cast<BinaryOperator>(LoopVal);
    if (!BinOp)
        return std::nullopt;

    // Check if one operand is the phi
    if (BinOp->getOperand(0) != Phi && BinOp->getOperand(1) != Phi)
        return std::nullopt;

    ReductionKind Kind = getReductionKind(BinOp->getOpcode(), Phi->getType());
    if (Kind == ReductionKind::None)
        return std::nullopt;

    ReductionInfo RI;
    RI.Phi = Phi;
    RI.Reducer = BinOp;
    RI.Kind = Kind;
    RI.InitialValue = Init;

    return RI;
}

/// Mark reduction for vectorizer with metadata
void markReduction(ReductionInfo &RI, LLVMContext &Ctx) {
    MDNode *ReductionMD = MDNode::get(Ctx, MDString::get(Ctx, "clove.reduction"));
    RI.Phi->setMetadata("clove.reduction.phi", ReductionMD);
    RI.Reducer->setMetadata("clove.reduction.op", ReductionMD);

    ++NumReductions;
    LLVM_DEBUG(dbgs() << "Identified reduction: " << *RI.Reducer << "\n");
}

bool detectAndMarkReductions(Loop *L) {
    bool Changed = false;
    LLVMContext &Ctx = L->getHeader()->getContext();

    for (auto &I : *L->getHeader()) {
        auto *Phi = dyn_cast<PHINode>(&I);
        if (!Phi)
            break;  // PHIs are always at the start

        if (auto RI = detectReduction(Phi, L)) {
            markReduction(*RI, Ctx);
            Changed = true;
        }
    }

    return Changed;
}

//===----------------------------------------------------------------------===//
// Stride Analysis
//===----------------------------------------------------------------------===//

/// Analyze memory access strides in a loop
struct StrideInfo {
    Value *Base;
    int64_t Stride;  // In bytes
    bool IsContiguous() const { return Stride == 1; }
};

std::optional<StrideInfo> analyzeStride(GetElementPtrInst *GEP, Loop *L,
                                         ScalarEvolution &SE) {
    if (GEP->getNumIndices() != 1)
        return std::nullopt;

    Value *Idx = GEP->getOperand(1);
    const SCEV *IdxSCEV = SE.getSCEV(Idx);

    // Check if index is an AddRec (affine in the loop)
    auto *AR = dyn_cast<SCEVAddRecExpr>(IdxSCEV);
    if (!AR || AR->getLoop() != L)
        return std::nullopt;

    // Get the stride (step of the AddRec)
    const SCEV *StepSCEV = AR->getStepRecurrence(SE);
    auto *StepConst = dyn_cast<SCEVConstant>(StepSCEV);
    if (!StepConst)
        return std::nullopt;

    StrideInfo SI;
    SI.Base = GEP->getPointerOperand();
    SI.Stride = StepConst->getAPInt().getSExtValue();

    return SI;
}

void analyzeLoopStrides(Loop *L, ScalarEvolution &SE) {
    LLVM_DEBUG(dbgs() << "Analyzing strides in loop: "
                      << L->getHeader()->getName() << "\n");

    for (auto *BB : L->blocks()) {
        for (auto &I : *BB) {
            Value *Ptr = nullptr;
            if (auto *LI = dyn_cast<LoadInst>(&I))
                Ptr = LI->getPointerOperand();
            else if (auto *SI = dyn_cast<StoreInst>(&I))
                Ptr = SI->getPointerOperand();
            else
                continue;

            auto *GEP = dyn_cast<GetElementPtrInst>(Ptr);
            if (!GEP)
                continue;

            if (auto SI = analyzeStride(GEP, L, SE)) {
                LLVM_DEBUG(dbgs() << "  Stride " << SI->Stride
                                  << " for: " << *GEP << "\n");

                // Add metadata for vectorizer
                if (SI->IsContiguous()) {
                    MDNode *ContiguousMD = MDNode::get(
                        I.getContext(),
                        MDString::get(I.getContext(), "clove.contiguous"));
                    I.setMetadata("clove.access.contiguous", ContiguousMD);
                }
            }
        }
    }
}

} // anonymous namespace

//===----------------------------------------------------------------------===//
// Pass Implementation
//===----------------------------------------------------------------------===//

PreservedAnalyses MemoryOptimizerPass::run(Function &F,
                                            FunctionAnalysisManager &AM) {
    auto &LI = AM.getResult<LoopAnalysis>(F);
    auto &AA = AM.getResult<AAManager>(F);
    auto &DT = AM.getResult<DominatorTreeAnalysis>(F);
    auto &SE = AM.getResult<ScalarEvolutionAnalysis>(F);

    bool Changed = false;

    // Process all loops
    for (auto *L : LI) {
        // Hoist invariant loads
        Changed |= hoistInvariantLoads(L, AA, DT, LI);

        // Detect and mark reductions
        Changed |= detectAndMarkReductions(L);

        // Analyze access strides (for debugging/metadata)
        analyzeLoopStrides(L, SE);

        // Process nested loops
        for (auto *SubL : L->getSubLoops()) {
            Changed |= hoistInvariantLoads(SubL, AA, DT, LI);
            Changed |= detectAndMarkReductions(SubL);
            analyzeLoopStrides(SubL, SE);
        }
    }

    if (Changed) {
        PreservedAnalyses PA;
        PA.preserveSet<CFGAnalyses>();
        return PA;
    }

    return PreservedAnalyses::all();
}

} // namespace clove
