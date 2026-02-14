cmake_minimum_required(VERSION 3.20)
project(clove-opt LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Find LLVM
find_package(LLVM REQUIRED CONFIG)
message(STATUS "Found LLVM ${LLVM_PACKAGE_VERSION}")
message(STATUS "Using LLVMConfig.cmake in: ${LLVM_DIR}")

# LLVM definitions and includes
add_definitions(${LLVM_DEFINITIONS})
include_directories(${LLVM_INCLUDE_DIRS})
include_directories(${CMAKE_SOURCE_DIR}/include)

# Use LLVM's cmake utilities
list(APPEND CMAKE_MODULE_PATH "${LLVM_CMAKE_DIR}")
include(AddLLVM)

# Compiler flags to match LLVM
if(NOT LLVM_ENABLE_RTTI)
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fno-rtti")
endif()

if(NOT LLVM_ENABLE_EH)
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fno-exceptions")
endif()

# Our passes as a loadable module
add_llvm_library(CloveOpt MODULE
    src/CloveOpt.cpp
    src/ElementwiseFusion.cpp
    src/LoopFusion.cpp
    src/MemoryOptimizer.cpp

    PLUGIN_TOOL
    opt
)

# Link against LLVM libraries
target_link_libraries(CloveOpt
    PRIVATE
    LLVMCore
    LLVMAnalysis
    LLVMTransformUtils
    LLVMScalarOpts
)

# Install
install(TARGETS CloveOpt
    LIBRARY DESTINATION lib
)

# Test target
add_custom_target(check
    COMMAND ${CMAKE_SOURCE_DIR}/scripts/run_tests.sh
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    COMMENT "Running tests..."
)
