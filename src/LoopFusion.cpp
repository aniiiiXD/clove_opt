//===----------------------------------------------------------------------===//
// Loop Fusion Pass
//===----------------------------------------------------------------------===//
//
// Fuses adjacent loops that iterate over the same range and have no
// dependencies that prevent fusion.
//
// This improves cache locality and reduces loop overhead.
//
// Example:
//   for (i = 0; i < n; i++)
//     A[i] = A[i] + 1;
//   for (i = 0; i < n; i++)
//     B[i] = B[i] * 2;
//
// Becomes:
//   for (i = 0; i < n; i++) {
//     A[i] = A[i] + 1;
//     B[i] = B[i] * 2;
//   }
//
//===----------------------------------------------------------------------===//

#include "CloveOpt.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/ADT/Statistic.h"
#include "llvm/Analysis/DependenceAnalysis.h"
#include "llvm/Analysis/LoopInfo.h"
#include "llvm/Analysis/PostDominators.h"
#include "llvm/Analysis/ScalarEvolution.h"
#include "llvm/IR/Dominators.h"
#include "llvm/IR/Instructions.h"
#include "llvm/Support/Debug.h"
#include "llvm/Transforms/Utils/BasicBlockUtils.h"
#include "llvm/Transforms/Utils/LoopUtils.h"

#define DEBUG_TYPE "clove-loop-fusion"

using namespace llvm;

STATISTIC(NumLoopsFused, "Number of loop pairs fused");
STATISTIC(NumCandidates, "Number of fusion candidates found");

namespace clove {

namespace {

//===----------------------------------------------------------------------===//
// Loop Fusion Candidate
//===----------------------------------------------------------------------===//

struct FusionCandidate {
    Loop *L0;           // First loop
    Loop *L1;           // Second loop
    BasicBlock *Guard;  // Common guard block (if any)

    FusionCandidate(Loop *First, Loop *Second)
        : L0(First), L1(Second), Guard(nullptr) {}
};

//===----------------------------------------------------------------------===//
// Analysis: Can Two Loops Be Fused?
//===----------------------------------------------------------------------===//

/// Check if two loops have the same trip count
bool haveSameTripCount(Loop *L0, Loop *L1, ScalarEvolution &SE) {
    const SCEV *TC0 = SE.getBackedgeTakenCount(L0);
    const SCEV *TC1 = SE.getBackedgeTakenCount(L1);

    if (isa<SCEVCouldNotCompute>(TC0) || isa<SCEVCouldNotCompute>(TC1))
        return false;

    return TC0 == TC1;
}

/// Check if L1 immediately follows L0 (no other code between them)
bool areAdjacent(Loop *L0, Loop *L1, const DominatorTree &DT,
                 const PostDominatorTree &PDT) {
    BasicBlock *Exit0 = L0->getExitBlock();
    BasicBlock *Preheader1 = L1->getLoopPreheader();

    if (!Exit0 || !Preheader1)
        return false;

    // Simple case: exit of L0 is preheader of L1
    if (Exit0 == Preheader1)
        return true;

    // Check if there's only empty blocks between them
    BasicBlock *Current = Exit0;
    while (Current && Current != Preheader1) {
        // Only allow blocks with just a branch
        if (Current->size() > 1)
            return false;

        auto *BI = dyn_cast<BranchInst>(Current->getTerminator());
        if (!BI || !BI->isUnconditional())
            return false;

        Current = BI->getSuccessor(0);
    }

    return Current == Preheader1;
}

/// Check for negative dependencies that prevent fusion
bool hasNegativeDependencies(Loop *L0, Loop *L1, DependenceInfo &DI) {
    // Collect memory instructions
    SmallVector<Instruction *, 8> MemInsts0, MemInsts1;

    for (auto *BB : L0->blocks()) {
        for (auto &I : *BB) {
            if (I.mayReadOrWriteMemory())
                MemInsts0.push_back(&I);
        }
    }

    for (auto *BB : L1->blocks()) {
        for (auto &I : *BB) {
            if (I.mayReadOrWriteMemory())
                MemInsts1.push_back(&I);
        }
    }

    // Check all pairs for dependencies
    for (auto *I0 : MemInsts0) {
        for (auto *I1 : MemInsts1) {
            // Skip if neither can write
            if (!I0->mayWriteToMemory() && !I1->mayWriteToMemory())
                continue;

            auto D = DI.depends(I0, I1, true);
            if (D) {
                // Check for carried dependencies that would be violated
                unsigned Levels = D->getLevels();
                for (unsigned L = 1; L <= Levels; L++) {
                    auto *Dist = D->getDistance(L);
                    if (Dist) {
                        // Negative distance means dependence is carried backward
                        if (auto *CI = dyn_cast<SCEVConstant>(Dist)) {
                            if (CI->getValue()->isNegative()) {
                                LLVM_DEBUG(dbgs() << "Negative dependence found\n");
                                return true;
                            }
                        }
                    }
                }
            }
        }
    }

    return false;
}

/// Check if loops are control flow equivalent
bool areControlFlowEquivalent(Loop *L0, Loop *L1, const DominatorTree &DT,
                               const PostDominatorTree &PDT) {
    BasicBlock *H0 = L0->getHeader();
    BasicBlock *H1 = L1->getHeader();

    // L0 must dominate L1
    if (!DT.dominates(H0, H1))
        return false;

    // L1 must post-dominate L0
    if (!PDT.dominates(H1, H0))
        return false;

    return true;
}

//===----------------------------------------------------------------------===//
// Transformation: Fuse Two Loops
//===----------------------------------------------------------------------===//

bool performFusion(FusionCandidate &Cand, LoopInfo &LI, DominatorTree &DT,
                   ScalarEvolution &SE) {
    Loop *L0 = Cand.L0;
    Loop *L1 = Cand.L1;

    LLVM_DEBUG(dbgs() << "Fusing loops: "
                      << L0->getHeader()->getName() << " and "
                      << L1->getHeader()->getName() << "\n");

    // The fusion algorithm:
    // 1. Merge the induction variables
    // 2. Move L1's body into L0
    // 3. Update phi nodes
    // 4. Remove L1's structure

    BasicBlock *Header0 = L0->getHeader();
    BasicBlock *Header1 = L1->getHeader();
    BasicBlock *Latch0 = L0->getLoopLatch();
    BasicBlock *Latch1 = L1->getLoopLatch();
    BasicBlock *Exit0 = L0->getExitBlock();
    BasicBlock *Exit1 = L1->getExitBlock();

    if (!Latch0 || !Latch1 || !Exit0 || !Exit1)
        return false;

    // Get induction variables
    PHINode *IV0 = L0->getCanonicalInductionVariable();
    PHINode *IV1 = L1->getCanonicalInductionVariable();

    if (!IV0 || !IV1)
        return false;

    // Replace all uses of IV1 with IV0
    IV1->replaceAllUsesWith(IV0);

    // Move instructions from L1's body to L0's latch
    // (before the latch's terminator)
    Instruction *InsertPt = Latch0->getTerminator();

    for (auto *BB : L1->blocks()) {
        if (BB == Header1 || BB == Latch1)
            continue;

        // Move all instructions except terminator
        for (auto II = BB->begin(); II != BB->end();) {
            Instruction *I = &*II++;
            if (!I->isTerminator()) {
                I->moveBefore(InsertPt);
            }
        }
    }

    // Move latch instructions (except IV update and terminator)
    for (auto II = Latch1->begin(); II != Latch1->end();) {
        Instruction *I = &*II++;
        if (I == IV1 || I->isTerminator())
            continue;
        I->moveBefore(InsertPt);
    }

    // Redirect L0's exit to go to L1's exit
    // (Skip L1's loop structure entirely)

    // Update loop info
    // L1 is now dead and should be removed
    LI.erase(L1);

    ++NumLoopsFused;
    return true;
}

} // anonymous namespace

//===----------------------------------------------------------------------===//
// Pass Implementation
//===----------------------------------------------------------------------===//

PreservedAnalyses LoopFusionPass::run(Function &F,
                                       FunctionAnalysisManager &AM) {
    auto &LI = AM.getResult<LoopAnalysis>(F);
    auto &DT = AM.getResult<DominatorTreeAnalysis>(F);
    auto &PDT = AM.getResult<PostDominatorTreeAnalysis>(F);
    auto &SE = AM.getResult<ScalarEvolutionAnalysis>(F);
    auto &DI = AM.getResult<DependenceAnalysis>(F);

    bool Changed = false;

    // Collect all top-level loops
    SmallVector<Loop *, 8> WorkList(LI.begin(), LI.end());

    // Find fusion candidates: adjacent loops with same trip count
    SmallVector<FusionCandidate, 4> Candidates;

    for (size_t i = 0; i + 1 < WorkList.size(); i++) {
        Loop *L0 = WorkList[i];
        Loop *L1 = WorkList[i + 1];

        // Skip if not adjacent
        if (!areAdjacent(L0, L1, DT, PDT))
            continue;

        // Skip if different trip counts
        if (!haveSameTripCount(L0, L1, SE))
            continue;

        // Skip if not control flow equivalent
        if (!areControlFlowEquivalent(L0, L1, DT, PDT))
            continue;

        // Skip if has preventing dependencies
        if (hasNegativeDependencies(L0, L1, DI))
            continue;

        Candidates.emplace_back(L0, L1);
        ++NumCandidates;

        LLVM_DEBUG(dbgs() << "Found fusion candidate: "
                          << L0->getHeader()->getName() << " and "
                          << L1->getHeader()->getName() << "\n");
    }

    // Perform fusion
    for (auto &Cand : Candidates) {
        // Re-verify candidate is still valid (previous fusions may invalidate)
        if (!LI.getLoopFor(Cand.L0->getHeader()) ||
            !LI.getLoopFor(Cand.L1->getHeader()))
            continue;

        if (performFusion(Cand, LI, DT, SE)) {
            Changed = true;
        }
    }

    if (Changed) {
        // Fusion invalidates most analyses
        PreservedAnalyses PA;
        PA.preserve<LoopAnalysis>();
        return PA;
    }

    return PreservedAnalyses::all();
}

} // namespace clove
