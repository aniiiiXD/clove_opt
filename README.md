# Clove Opt

Custom LLVM optimization passes for ML/tensor workloads. Part of the [CloveOS](https://cloveos.com) ecosystem.

## Passes

### 1. Loop Fusion (`clove-loop-fusion`)

Fuses adjacent loops with the same trip count and no preventing dependencies.

**Before:**
```c
for (i = 0; i < n; i++)
    A[i] = A[i] + 1;
for (i = 0; i < n; i++)
    B[i] = B[i] * 2;
```

**After:**
```c
for (i = 0; i < n; i++) {
    A[i] = A[i] + 1;
    B[i] = B[i] * 2;
}
```

**Benefits:** Reduced loop overhead, better instruction cache utilization.

### 2. Elementwise Fusion (`clove-elementwise-fusion`)

Fuses producer-consumer elementwise operations to eliminate intermediate memory traffic.

**Before:**
```c
for (i = 0; i < n; i++)
    A[i] = B[i] + C[i];  // Write to A
for (i = 0; i < n; i++)
    D[i] = A[i] * 2;     // Read from A
```

**After:**
```c
for (i = 0; i < n; i++) {
    float t = B[i] + C[i];  // Keep in register
    A[i] = t;
    D[i] = t * 2;           // No reload needed
}
```

**Benefits:** Reduced memory bandwidth, intermediate values stay in registers.

### 3. Memory Optimizer (`clove-memory-opt`)

Multiple memory-related optimizations:

- **Load Hoisting**: Moves loop-invariant loads to preheader
- **Reduction Detection**: Identifies sum/product/min/max reductions
- **Stride Analysis**: Detects and annotates contiguous vs strided access

## Building

### Requirements

- LLVM 15+ (tested with 17)
- CMake 3.20+
- C++17 compiler

### Build Steps

```bash
# Clone
git clone https://github.com/yourname/clove-opt
cd clove-opt

# Build
mkdir build && cd build
cmake .. -DLLVM_DIR=/path/to/llvm/lib/cmake/llvm
make -j$(nproc)

# Test
../scripts/run_tests.sh
```

### Finding LLVM

```bash
# If LLVM is installed system-wide:
cmake ..

# If using custom LLVM build:
cmake .. -DLLVM_DIR=/opt/llvm-17/lib/cmake/llvm

# Using llvm-config:
cmake .. -DLLVM_DIR=$(llvm-config --cmakedir)
```

## Usage

### Running Passes

```bash
# Load plugin and run a single pass
opt -load-pass-plugin=./build/libCloveOpt.so \
    -passes=clove-loop-fusion \
    -S input.ll -o output.ll

# Run all Clove passes
opt -load-pass-plugin=./build/libCloveOpt.so \
    -passes=clove-opt \
    -S input.ll -o output.ll

# With debug output
opt -load-pass-plugin=./build/libCloveOpt.so \
    -passes=clove-memory-opt \
    -debug-only=clove-memory-opt \
    -S input.ll

# With statistics
opt -load-pass-plugin=./build/libCloveOpt.so \
    -passes=clove-opt \
    -stats \
    -S input.ll
```

### Available Pass Names

| Pass Name | Description |
|-----------|-------------|
| `clove-loop-fusion` | Fuse adjacent loops |
| `clove-elementwise-fusion` | Fuse producer-consumer ops |
| `clove-memory-opt` | Memory optimizations |
| `clove-opt` | Run all passes |

### Integration with Clang

```bash
# Use with clang via -mllvm
clang -O2 -fpass-plugin=./build/libCloveOpt.so \
      -mllvm -passes=clove-opt \
      -c input.c -o output.o
```

## Project Structure

```
clove-opt/
├── CMakeLists.txt
├── include/
│   └── CloveOpt.h           # Pass declarations
├── src/
│   ├── CloveOpt.cpp         # Plugin registration
│   ├── ElementwiseFusion.cpp
│   ├── LoopFusion.cpp
│   └── MemoryOptimizer.cpp
├── test/
│   ├── fusion_candidate.ll
│   ├── elementwise.ll
│   └── reduction.ll
└── scripts/
    ├── run_tests.sh
    └── demo.sh
```

## How It Works

### Pass Registration (New Pass Manager)

```cpp
// Register with PassBuilder
PB.registerPipelineParsingCallback(
    [](StringRef Name, FunctionPassManager &FPM, ...) {
        if (Name == "clove-loop-fusion") {
            FPM.addPass(LoopFusionPass());
            return true;
        }
        return false;
    });
```

### Analysis Usage

Passes request analyses through the FunctionAnalysisManager:

```cpp
PreservedAnalyses run(Function &F, FunctionAnalysisManager &AM) {
    auto &LI = AM.getResult<LoopAnalysis>(F);
    auto &SE = AM.getResult<ScalarEvolutionAnalysis>(F);
    auto &DI = AM.getResult<DependenceAnalysis>(F);
    // ... use analyses
}
```

### Key LLVM Concepts Used

| Concept | Purpose |
|---------|---------|
| `LoopInfo` | Loop structure analysis |
| `ScalarEvolution` | Trip counts, induction vars |
| `DependenceInfo` | Memory dependence analysis |
| `AliasAnalysis` | Pointer aliasing |
| `DominatorTree` | Control flow dominance |

## Writing Your Own Pass

```cpp
#include "llvm/IR/PassManager.h"
#include "llvm/Passes/PassPlugin.h"

class MyPass : public llvm::PassInfoMixin<MyPass> {
public:
    llvm::PreservedAnalyses run(llvm::Function &F,
                                 llvm::FunctionAnalysisManager &AM) {
        // Your transformation here
        return llvm::PreservedAnalyses::all();
    }
};
```

## Performance Impact

Target workloads:
- Matrix operations (GEMM-like loops)
- Elementwise tensor operations
- Reduction patterns (sum, dot product)

Expected improvements:
- 10-30% reduction in memory traffic for fusable loops
- Better vectorization due to reduction detection
- Reduced loop overhead

## License

MIT

## See Also

- [Clove Compute](../clove-compute) - CUDA inference runtime
- [CloveOS](https://cloveos.com) - Agent orchestration platform
