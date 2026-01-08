cmake_minimum_required(VERSION 3.10)
project(antigravity_alloc C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# Compiler flags
set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -Wall -Wextra -g")
set(CMAKE_C_FLAGS_RELEASE "-O3 -DNDEBUG")
set(CMAKE_C_FLAGS_DEBUG "-O0 -g -DAG_DEBUG")

# Include directories
include_directories(${CMAKE_SOURCE_DIR}/include)
include_directories(${CMAKE_SOURCE_DIR}/src)

# Source files for the allocator library
set(ALLOC_SOURCES
    src/alloc/interposer.c
    src/alloc/regions.c
    src/alloc/page_manager.c
    src/policy/policy.c
    src/policy/heuristic.c
    src/policy/bandit.c
    src/telemetry/stats.c
)

# Build shared library
add_library(antigravity_alloc SHARED ${ALLOC_SOURCES})
target_link_libraries(antigravity_alloc dl pthread m)

# Test executable
add_executable(test_basic tests/test_basic.c)
target_link_libraries(test_basic antigravity_alloc)

# Fragmentation benchmark
add_executable(bench_frag src/tools/bench_frag.c)
target_link_libraries(bench_frag antigravity_alloc)

# Bandit policy test
add_executable(test_bandit tests/test_bandit.c)
target_link_libraries(test_bandit antigravity_alloc)

# Install
install(TARGETS antigravity_alloc LIBRARY DESTINATION lib)
install(FILES include/ag_alloc.h DESTINATION include)
