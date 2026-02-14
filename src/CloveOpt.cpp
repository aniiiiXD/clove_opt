//===----------------------------------------------------------------------===//
// Clove Optimization Passes - Plugin Registration
//===----------------------------------------------------------------------===//
//
// Custom LLVM optimization passes for ML/tensor workloads.
// Load with: opt -load-pass-plugin=libCloveOpt.so
//
//===----------------------------------------------------------------------===//

#include "CloveOpt.h"
#include "llvm/Passes/PassBuilder.h"
#include "llvm/Passes/PassPlugin.h"
#include "llvm/Support/raw_ostream.h"

using namespace llvm;

namespace clove {

//===----------------------------------------------------------------------===//
// Pass Registration
//===----------------------------------------------------------------------===//

void registerCloveOptPasses(PassBuilder &PB) {
    // Register our passes with the pass builder

    // Function passes
    PB.registerPipelineParsingCallback(
        [](StringRef Name, FunctionPassManager &FPM,
           ArrayRef<PassBuilder::PipelineElement>) {
            if (Name == "clove-elementwise-fusion") {
                FPM.addPass(ElementwiseFusionPass());
                return true;
            }
            if (Name == "clove-loop-fusion") {
                FPM.addPass(LoopFusionPass());
                return true;
            }
            if (Name == "clove-memory-opt") {
                FPM.addPass(MemoryOptimizerPass());
                return true;
            }
            // Meta pass that runs all Clove optimizations
            if (Name == "clove-opt") {
                FPM.addPass(LoopFusionPass());
                FPM.addPass(ElementwiseFusionPass());
                FPM.addPass(MemoryOptimizerPass());
                return true;
            }
            return false;
        });

    // Register for O2/O3 optimization pipeline (optional)
    PB.registerPeepholeEPCallback(
        [](FunctionPassManager &FPM, OptimizationLevel Level) {
            if (Level.getSpeedupLevel() >= 2) {
                // Could add passes here to run automatically at O2/O3
                // FPM.addPass(ElementwiseFusionPass());
            }
        });
}

} // namespace clove

//===----------------------------------------------------------------------===//
// Plugin Entry Point
//===----------------------------------------------------------------------===//

extern "C" LLVM_ATTRIBUTE_WEAK ::llvm::PassPluginLibraryInfo
llvmGetPassPluginInfo() {
    return {
        LLVM_PLUGIN_API_VERSION,
        "CloveOpt",
        LLVM_VERSION_STRING,
        [](PassBuilder &PB) {
            clove::registerCloveOptPasses(PB);

            errs() << "Clove Optimization Passes loaded\n";
            errs() << "  Available passes:\n";
            errs() << "    -passes=clove-elementwise-fusion\n";
            errs() << "    -passes=clove-loop-fusion\n";
            errs() << "    -passes=clove-memory-opt\n";
            errs() << "    -passes=clove-opt (runs all)\n";
        }
    };
}
