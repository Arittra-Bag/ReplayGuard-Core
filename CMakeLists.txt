cmake_minimum_required(VERSION 3.16)
project(ReplayGuardCore LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(replayguard_core_lib
    src/types.cpp
    src/config.cpp
    src/parser.cpp
    src/engine.cpp
    src/invariants.cpp
    src/bench.cpp
    src/risk/policy.cpp
    src/protocol/market_data.cpp
    src/protocol/order_entry.cpp
    src/journal/journal.cpp
    src/replay/recovery.cpp
    src/synthetic/generator.cpp
)

target_include_directories(replayguard_core_lib PUBLIC include)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(replayguard_core_lib PRIVATE -Wall -Wextra -Wpedantic)
endif()

option(REPLAYGUARD_ENABLE_SANITIZERS "Enable address/undefined sanitizers (clang/gcc)" OFF)
if(REPLAYGUARD_ENABLE_SANITIZERS AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(replayguard_core_lib PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(replayguard_core_lib PRIVATE -fsanitize=address,undefined)
endif()

add_executable(replayguard_core src/main.cpp)
target_link_libraries(replayguard_core PRIVATE replayguard_core_lib)

add_executable(replayguard_tests tests/test_main.cpp)
target_link_libraries(replayguard_tests PRIVATE replayguard_core_lib)

enable_testing()
add_test(NAME replayguard_tests COMMAND replayguard_tests)

option(REPLAYGUARD_ENABLE_FUZZERS "Build libFuzzer targets with clang" OFF)
if(REPLAYGUARD_ENABLE_FUZZERS AND CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    add_executable(fuzz_config fuzz/fuzz_config.cpp)
    target_compile_options(fuzz_config PRIVATE -fsanitize=fuzzer,address)
    target_link_options(fuzz_config PRIVATE -fsanitize=fuzzer,address)
    target_link_libraries(fuzz_config PRIVATE replayguard_core_lib)

    add_executable(fuzz_parser fuzz/fuzz_parser.cpp)
    target_compile_options(fuzz_parser PRIVATE -fsanitize=fuzzer,address)
    target_link_options(fuzz_parser PRIVATE -fsanitize=fuzzer,address)
    target_link_libraries(fuzz_parser PRIVATE replayguard_core_lib)

    add_executable(fuzz_protocol fuzz/fuzz_protocol.cpp)
    target_compile_options(fuzz_protocol PRIVATE -fsanitize=fuzzer,address)
    target_link_options(fuzz_protocol PRIVATE -fsanitize=fuzzer,address)
    target_link_libraries(fuzz_protocol PRIVATE replayguard_core_lib)
endif()
