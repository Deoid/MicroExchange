cmake_minimum_required(VERSION 3.24)

project(MicroExchange
    VERSION 0.1.0
    DESCRIPTION "Deterministic event-sourced stock exchange"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(MICROEXCHANGE_BUILD_TESTS "Build unit and integration tests" ON)
option(MICROEXCHANGE_BUILD_BENCHMARKS "Build Google Benchmark targets" OFF)
option(MICROEXCHANGE_BUILD_FUZZERS "Build libFuzzer targets" OFF)
option(MICROEXCHANGE_ENABLE_ASAN "Enable AddressSanitizer" OFF)
option(MICROEXCHANGE_ENABLE_UBSAN "Enable UndefinedBehaviorSanitizer" OFF)
option(MICROEXCHANGE_ENABLE_TSAN "Enable ThreadSanitizer" OFF)

if(MICROEXCHANGE_ENABLE_TSAN AND (MICROEXCHANGE_ENABLE_ASAN OR MICROEXCHANGE_ENABLE_UBSAN))
    message(FATAL_ERROR "TSan cannot be combined with ASan or UBSan")
endif()

add_library(microexchange_warnings INTERFACE)
if(MSVC)
    target_compile_options(microexchange_warnings INTERFACE /W4 /WX /permissive-)
else()
    target_compile_options(microexchange_warnings INTERFACE
        -Wall
        -Wextra
        -Wpedantic
        -Werror
        -Wconversion
        -Wsign-conversion
        -Wshadow
        -Wnon-virtual-dtor
        -Wold-style-cast
    )
endif()

add_library(microexchange_sanitizers INTERFACE)
if(NOT MSVC)
    set(_san_flags "")
    if(MICROEXCHANGE_ENABLE_ASAN)
        list(APPEND _san_flags -fsanitize=address)
    endif()
    if(MICROEXCHANGE_ENABLE_UBSAN)
        list(APPEND _san_flags -fsanitize=undefined -fno-sanitize-recover=all)
    endif()
    if(MICROEXCHANGE_ENABLE_TSAN)
        list(APPEND _san_flags -fsanitize=thread)
    endif()
    if(_san_flags)
        target_compile_options(microexchange_sanitizers INTERFACE ${_san_flags} -fno-omit-frame-pointer)
        target_link_options(microexchange_sanitizers INTERFACE ${_san_flags})
    endif()
endif()

add_library(microexchange_core STATIC
    src/core/version.cpp
    src/core/order_book.cpp
    src/wal/crc32c.cpp
    src/wal/wal.cpp
    src/ledger/ledger.cpp
    src/engine/exchange_engine.cpp
    src/sim/bots.cpp
    src/gateway/json_lite.cpp
)
target_include_directories(microexchange_core
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_link_libraries(microexchange_core
    PUBLIC
        microexchange_warnings
        microexchange_sanitizers
)

find_package(Threads REQUIRED)
target_link_libraries(microexchange_core PUBLIC Threads::Threads)

find_path(MICROEXCHANGE_BOOST_INCLUDE_DIR NAMES boost/beast/core.hpp)
if(MICROEXCHANGE_BOOST_INCLUDE_DIR)
    message(STATUS "Found Boost headers at ${MICROEXCHANGE_BOOST_INCLUDE_DIR}; enabling Boost.Asio/Beast gateway")
    set(Boost_FOUND TRUE)
    add_library(microexchange_gateway STATIC
        src/gateway/gateway_server.cpp
    )
    target_include_directories(microexchange_gateway
        PUBLIC
            ${MICROEXCHANGE_BOOST_INCLUDE_DIR}
    )
    target_link_libraries(microexchange_gateway
        PUBLIC
            microexchange_core
    )
    target_compile_definitions(microexchange_gateway PUBLIC MICROEXCHANGE_HAS_BOOST=1)
else()
    set(Boost_FOUND FALSE)
endif()

add_executable(microexchange_node
    src/app/main.cpp
)
target_link_libraries(microexchange_node
    PRIVATE
        microexchange_core
        $<$<BOOL:${Boost_FOUND}>:microexchange_gateway>
)

add_executable(microexchange_replay
    tools/replay/main.cpp
)
target_link_libraries(microexchange_replay
    PRIVATE
        microexchange_core
)

add_executable(microexchange_load_bench
    tools/load_test/main.cpp
)
target_link_libraries(microexchange_load_bench
    PRIVATE
        microexchange_core
)

add_executable(microexchange_kill9_driver
    tools/kill9_driver/main.cpp
)
target_link_libraries(microexchange_kill9_driver
    PRIVATE
        microexchange_core
)

if(MICROEXCHANGE_BUILD_BENCHMARKS)
    find_package(benchmark QUIET)
    if(NOT benchmark_FOUND)
        include(FetchContent)
        set(BENCHMARK_ENABLE_TESTING OFF CACHE BOOL "" FORCE)
        set(BENCHMARK_ENABLE_GTEST_TESTS OFF CACHE BOOL "" FORCE)
        FetchContent_Declare(
            googlebenchmark
            GIT_REPOSITORY https://github.com/google/benchmark.git
            GIT_TAG v1.9.1
        )
        FetchContent_MakeAvailable(googlebenchmark)
    endif()
    add_executable(microexchange_bench
        bench/bench_order_book.cpp
    )
    target_link_libraries(microexchange_bench
        PRIVATE
            microexchange_core
            benchmark::benchmark
    )
endif()

if(MICROEXCHANGE_BUILD_TESTS)
    enable_testing()
    find_package(GTest REQUIRED)

    add_executable(microexchange_unit_tests
        tests/unit/test_types.cpp
        tests/unit/test_flat_order_map.cpp
        tests/unit/test_order_book.cpp
        tests/unit/test_spsc_ring.cpp
        tests/unit/test_wire.cpp
        tests/unit/test_wal.cpp
        tests/unit/test_ledger.cpp
        tests/unit/test_replay.cpp
        tests/unit/test_bots.cpp
        tests/unit/test_json_lite.cpp
        tests/differential/test_differential_matching.cpp
    )
    target_include_directories(microexchange_unit_tests
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/differential
    )
    target_link_libraries(microexchange_unit_tests
        PRIVATE
            microexchange_core
            GTest::gtest_main
    )

    include(GoogleTest)
    gtest_discover_tests(microexchange_unit_tests)
endif()
