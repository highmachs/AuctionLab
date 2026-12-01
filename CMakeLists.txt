cmake_minimum_required(VERSION 3.24)
project(AuctionLab VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(AUCTIONLAB_BUILD_TESTS "Build C++ unit and integration tests" ON)
option(AUCTIONLAB_BUILD_BENCHMARKS "Build Google Benchmark suites" ON)
option(AUCTIONLAB_BUILD_PYTHON "Build pybind11 Python bindings" ON)

if(MSVC)
  add_compile_options(/W4 /permissive- /EHsc)
else()
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

include(FetchContent)

# nlohmann/json
FetchContent_Declare(
  nlohmann_json
  GIT_REPOSITORY https://github.com/nlohmann/json.git
  GIT_TAG v3.11.3
  GIT_SHALLOW TRUE
)

# yaml-cpp
set(YAML_CPP_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(YAML_CPP_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(YAML_CPP_BUILD_CONTRIB OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
  yaml-cpp
  GIT_REPOSITORY https://github.com/jbeder/yaml-cpp.git
  GIT_TAG 0.8.0
  GIT_SHALLOW TRUE
)

# spdlog
set(SPDLOG_BUILD_EXAMPLE OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
  spdlog
  GIT_REPOSITORY https://github.com/gabime/spdlog.git
  GIT_TAG v1.14.1
  GIT_SHALLOW TRUE
)

# CLI11
set(CLI11_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(CLI11_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
  CLI11
  GIT_REPOSITORY https://github.com/CLIUtils/CLI11.git
  GIT_TAG v2.4.2
  GIT_SHALLOW TRUE
)

FetchContent_MakeAvailable(nlohmann_json yaml-cpp spdlog CLI11)

# Core simulation library (independent of Python)
file(GLOB_RECURSE AUCTIONLAB_CORE_SOURCES CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/cpp/src/*.cpp"
)
# Exclude cli/main.cpp from the core library
list(FILTER AUCTIONLAB_CORE_SOURCES EXCLUDE REGEX "cpp/src/cli/main\\.cpp$")

add_library(auctionlab_core STATIC ${AUCTIONLAB_CORE_SOURCES})
target_include_directories(auctionlab_core
  PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/cpp/include"
)
target_link_libraries(auctionlab_core
  PUBLIC
    nlohmann_json::nlohmann_json
    yaml-cpp::yaml-cpp
    spdlog::spdlog
)

# CLI executable
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/cpp/src/cli/main.cpp")
  add_executable(auctionlab_cli "${CMAKE_CURRENT_SOURCE_DIR}/cpp/src/cli/main.cpp")
  set_target_properties(auctionlab_cli PROPERTIES OUTPUT_NAME "auctionlab")
  target_link_libraries(auctionlab_cli PRIVATE auctionlab_core CLI11::CLI11)
endif()

# Tests
if(AUCTIONLAB_BUILD_TESTS)
  FetchContent_Declare(
    Catch2
    GIT_REPOSITORY https://github.com/catchorg/Catch2.git
    GIT_TAG v3.7.1
    GIT_SHALLOW TRUE
  )
  FetchContent_MakeAvailable(Catch2)
  enable_testing()
  include(CTest)

  file(GLOB_RECURSE AUCTIONLAB_TEST_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/cpp/*.cpp"
  )
  if(AUCTIONLAB_TEST_SOURCES)
    add_executable(auctionlab_tests ${AUCTIONLAB_TEST_SOURCES})
    target_link_libraries(auctionlab_tests PRIVATE auctionlab_core Catch2::Catch2WithMain)
    include(Catch)
    catch_discover_tests(auctionlab_tests WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
  endif()
endif()

# Benchmarks
if(AUCTIONLAB_BUILD_BENCHMARKS)
  set(BENCHMARK_ENABLE_TESTING OFF CACHE BOOL "" FORCE)
  set(BENCHMARK_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
  set(BENCHMARK_ENABLE_WERROR OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(
    googlebenchmark
    GIT_REPOSITORY https://github.com/google/benchmark.git
    GIT_TAG v1.9.1
    GIT_SHALLOW TRUE
  )
  FetchContent_MakeAvailable(googlebenchmark)

  file(GLOB_RECURSE AUCTIONLAB_BENCH_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/benchmarks/*.cpp"
  )
  list(FILTER AUCTIONLAB_BENCH_SOURCES EXCLUDE REGEX "bench_latency\\.cpp$")
  if(AUCTIONLAB_BENCH_SOURCES)
    add_executable(auctionlab_benchmarks ${AUCTIONLAB_BENCH_SOURCES})
    target_link_libraries(auctionlab_benchmarks PRIVATE auctionlab_core benchmark::benchmark_main)
  endif()
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/benchmarks/engine/bench_latency.cpp")
    add_executable(auctionlab_latency "${CMAKE_CURRENT_SOURCE_DIR}/benchmarks/engine/bench_latency.cpp")
    target_link_libraries(auctionlab_latency PRIVATE auctionlab_core)
  endif()
endif()

# Python bindings
if(AUCTIONLAB_BUILD_PYTHON AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/bindings/python/CMakeLists.txt")
  add_subdirectory(bindings/python)
endif()
