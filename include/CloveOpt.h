#ifndef CLOVE_OPT_H
#define CLOVE_OPT_H

#include "llvm/IR/PassManager.h"
#include "llvm/Passes/PassBuilder.h"
#include "llvm/Passes/PassPlugin.h"

namespace clove {

//===----------------------------------------------------------------------===//
// Elementwise Fusion Pass
//===----------------------------------------------------------------------===//
// Fuses adjacent elementwise operations into single loops.
// Before:
//   for i: A[i] = B[i] + C[i]
//   for i: D[i] = A[i] * 2
// After:
//   for i: t = B[i] + C[i]; D[i] = t * 2
//
class ElementwiseFusionPass
    : public llvm::PassInfoMixin<ElementwiseFusionPass> {
public:
    llvm::PreservedAnalyses run(llvm::Function &F,
                                 llvm::FunctionAnalysisManager &AM);

    static bool isRequired() { return false; }
};

//===----------------------------------------------------------------------===//
// Loop Fusion Pass
//===----------------------------------------------------------------------===//
// Fuses adjacent loops with same trip count and no dependencies.
//
class LoopFusionPass : public llvm::PassInfoMixin<LoopFusionPass> {
public:
    llvm::PreservedAnalyses run(llvm::Function &F,
                                 llvm::FunctionAnalysisManager &AM);

    static bool isRequired() { return false; }
};

//===----------------------------------------------------------------------===//
// Memory Access Optimizer Pass
//===----------------------------------------------------------------------===//
// Optimizes memory access patterns:
// - Converts strided access to sequential where possible
// - Hoists loop-invariant loads
// - Identifies and optimizes reduction patterns
//
class MemoryOptimizerPass : public llvm::PassInfoMixin<MemoryOptimizerPass> {
public:
    llvm::PreservedAnalyses run(llvm::Function &F,
                                 llvm::FunctionAnalysisManager &AM);

    static bool isRequired() { return false; }
};

//===----------------------------------------------------------------------===//
// Pass Registration
//===----------------------------------------------------------------------===//

void registerCloveOptPasses(llvm::PassBuilder &PB);

} // namespace clove

#endif // CLOVE_OPT_H
