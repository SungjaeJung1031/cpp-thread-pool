cmake_minimum_required(VERSION 3.20)
project(cpp_thread_pool VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(TP_BUILD_TESTS "Build unit tests" ON)
option(TP_BUILD_BENCHMARKS "Build benchmarks" ON)
option(TP_BUILD_EXAMPLES "Build memory-order examples" ON)
set(TP_SANITIZER "" CACHE STRING "Sanitizer to enable: address, thread, or empty")

find_package(Threads REQUIRED)

add_library(tp INTERFACE)
add_library(tp::tp ALIAS tp)
target_include_directories(tp INTERFACE
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:include>)
target_compile_features(tp INTERFACE cxx_std_20)
target_link_libraries(tp INTERFACE Threads::Threads)

# Warnings and sanitizers for everything built in this project
add_library(tp_project_options INTERFACE)
if(MSVC)
  target_compile_options(tp_project_options INTERFACE /W4 /permissive-)
else()
  target_compile_options(tp_project_options INTERFACE -Wall -Wextra -Wpedantic -Wshadow -Wconversion)
endif()
if(TP_SANITIZER)
  target_compile_options(tp_project_options INTERFACE -fsanitize=${TP_SANITIZER} -fno-omit-frame-pointer -g)
  target_link_options(tp_project_options INTERFACE -fsanitize=${TP_SANITIZER})
endif()

include(FetchContent)

if(TP_BUILD_TESTS)
  enable_testing()
  FetchContent_Declare(googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG v1.15.2
    GIT_SHALLOW TRUE)
  set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
  FetchContent_MakeAvailable(googletest)
  add_subdirectory(tests)
endif()

if(TP_BUILD_BENCHMARKS)
  FetchContent_Declare(benchmark
    GIT_REPOSITORY https://github.com/google/benchmark.git
    GIT_TAG v1.9.1
    GIT_SHALLOW TRUE)
  set(BENCHMARK_ENABLE_TESTING OFF CACHE BOOL "" FORCE)
  set(BENCHMARK_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
  FetchContent_MakeAvailable(benchmark)
  add_subdirectory(bench)
endif()

if(TP_BUILD_EXAMPLES)
  add_subdirectory(examples)
endif()
