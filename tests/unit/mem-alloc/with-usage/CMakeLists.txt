# Copyright (C) 2026 Intel Corporation.  All rights reserved.
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

wamr_unit_test_suite_run_modes(mem-alloc-with-usage MODES classic-interp)
if(NOT WAMR_UNIT_TEST_SUITE_ENABLED)
  return()
endif()

# The allocator callbacks hand linear memory byte sizes larger than 4 GiB
# to the embedder, so the suite runs with WASM_MEM_ALLOC_WITH_USAGE on and
# checks that a size_t allocator receives the full sizes.
set(WAMR_BUILD_ALLOC_WITH_USAGE 1)
set(WAMR_DISABLE_HW_BOUND_CHECK 1)

include(../../unit_common.cmake)

include_directories(${CMAKE_CURRENT_SOURCE_DIR})

file(GLOB_RECURSE source_all ${CMAKE_CURRENT_SOURCE_DIR}/*.cc)

set(unit_test_sources
  ${source_all}
  ${WAMR_RUNTIME_LIB_SOURCE}
  ${UNCOMMON_SHARED_SOURCE}
)

add_executable(mem_alloc_with_usage_test ${unit_test_sources})
target_link_libraries(mem_alloc_with_usage_test gtest_main)

wamr_unit_test_compile_wat_to_wasm(
  TARGET mem_alloc_with_usage_test
  SOURCE ${CMAKE_CURRENT_SOURCE_DIR}/wasm-apps/mem_full.wat
  OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/mem_full.wasm
)

wamr_unit_test_compile_wat_to_wasm(
  TARGET mem_alloc_with_usage_test
  SOURCE ${CMAKE_CURRENT_SOURCE_DIR}/wasm-apps/mem_grow.wat
  OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/mem_grow.wasm
)

gtest_discover_tests(mem_alloc_with_usage_test)
