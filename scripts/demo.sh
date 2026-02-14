#!/bin/bash
# Demonstrate Clove Optimization Passes

set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_DIR="$(dirname "$SCRIPT_DIR")"
BUILD_DIR="${PROJECT_DIR}/build"
TEST_DIR="${PROJECT_DIR}/test"

# Check if build exists
if [ ! -f "${BUILD_DIR}/libCloveOpt.so" ]; then
    echo "Error: libCloveOpt.so not found. Build first."
    exit 1
fi

echo "=============================================="
echo "Clove Optimization Passes Demo"
echo "=============================================="
echo ""

# Demo 1: Show the plugin loading
echo "1. Loading the plugin:"
echo "   opt -load-pass-plugin=build/libCloveOpt.so -passes=clove-opt -S test.ll"
echo ""

# Demo 2: Show pass on reduction
echo "2. Memory Optimizer on reduction pattern:"
echo "   Input IR:"
head -20 "${TEST_DIR}/reduction.ll" | grep -v "^;" | head -15
echo "   ..."
echo ""

echo "   Running: opt -passes=clove-memory-opt"
opt -load-pass-plugin="${BUILD_DIR}/libCloveOpt.so" \
    -passes=clove-memory-opt \
    -S "${TEST_DIR}/reduction.ll" 2>&1 | head -30

echo ""
echo "=============================================="

# Demo 3: Debug output
echo "3. With debug output:"
echo "   opt -passes=clove-memory-opt -debug-only=clove-memory-opt"
echo ""

# Demo 4: Show stats
echo "4. Statistics:"
opt -load-pass-plugin="${BUILD_DIR}/libCloveOpt.so" \
    -passes=clove-memory-opt \
    -stats \
    -S "${TEST_DIR}/reduction.ll" 2>&1 | grep -E "(clove|Statistic)" || true

echo ""
echo "=============================================="
echo "Done!"
