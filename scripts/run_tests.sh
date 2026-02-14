#!/bin/bash
# Run Clove Optimization Pass Tests

set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_DIR="$(dirname "$SCRIPT_DIR")"
BUILD_DIR="${PROJECT_DIR}/build"
TEST_DIR="${PROJECT_DIR}/test"

# Colors
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
NC='\033[0m' # No Color

# Check if build exists
if [ ! -f "${BUILD_DIR}/libCloveOpt.so" ]; then
    echo -e "${RED}Error: libCloveOpt.so not found. Build first:${NC}"
    echo "  mkdir build && cd build && cmake .. && make"
    exit 1
fi

echo "=========================================="
echo "Clove Optimization Pass Tests"
echo "=========================================="
echo ""

PASSED=0
FAILED=0

run_test() {
    local name=$1
    local test_file=$2
    local pass=$3

    echo -n "Testing ${name}... "

    if opt -load-pass-plugin="${BUILD_DIR}/libCloveOpt.so" \
           -passes="${pass}" \
           -S "${test_file}" > /dev/null 2>&1; then
        echo -e "${GREEN}PASS${NC}"
        ((PASSED++))
    else
        echo -e "${RED}FAIL${NC}"
        ((FAILED++))
    fi
}

# Run tests
run_test "Loop Fusion" "${TEST_DIR}/fusion_candidate.ll" "clove-loop-fusion"
run_test "Elementwise Fusion" "${TEST_DIR}/elementwise.ll" "clove-elementwise-fusion"
run_test "Memory Optimizer" "${TEST_DIR}/reduction.ll" "clove-memory-opt"
run_test "All Passes" "${TEST_DIR}/fusion_candidate.ll" "clove-opt"

echo ""
echo "=========================================="
echo -e "Results: ${GREEN}${PASSED} passed${NC}, ${RED}${FAILED} failed${NC}"
echo "=========================================="

exit $FAILED
