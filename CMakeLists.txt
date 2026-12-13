cmake_minimum_required(VERSION 3.20)
project(benchrun LANGUAGES CXX)

option(BENCHRUN_ENABLE_SANITIZERS "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)

set(BENCHRUN_INCLUDE_DIRS
    ${CMAKE_CURRENT_SOURCE_DIR}/src/cli
    ${CMAKE_CURRENT_SOURCE_DIR}/src/benchmark
    ${CMAKE_CURRENT_SOURCE_DIR}/src/reporting
)

add_executable(benchrun
    src/app/main.cpp
    src/cli/cli.cpp
    src/cli/interactive_cli.cpp
    src/benchmark/datasets.cpp
    src/benchmark/runner.cpp
    src/benchmark/stats.cpp
    src/reporting/reporter.cpp
)

target_compile_features(benchrun PRIVATE cxx_std_20)
target_compile_options(benchrun PRIVATE -Wall -Wextra -Wpedantic)
target_include_directories(benchrun PRIVATE ${BENCHRUN_INCLUDE_DIRS})
if(BENCHRUN_ENABLE_SANITIZERS)
    target_compile_options(benchrun PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(benchrun PRIVATE -fsanitize=address,undefined)
endif()

enable_testing()
add_executable(benchrun_unit_tests
    tests/unit_tests.cpp
    src/cli/cli.cpp
    src/benchmark/datasets.cpp
    src/benchmark/runner.cpp
    src/benchmark/stats.cpp
)
target_compile_features(benchrun_unit_tests PRIVATE cxx_std_20)
target_compile_options(benchrun_unit_tests PRIVATE -Wall -Wextra -Wpedantic)
target_include_directories(benchrun_unit_tests PRIVATE ${BENCHRUN_INCLUDE_DIRS})
add_test(NAME benchrun_unit COMMAND benchrun_unit_tests)
add_test(NAME benchrun_smoke COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/tests/smoke.sh
         ${CMAKE_CURRENT_BINARY_DIR}/benchrun)
