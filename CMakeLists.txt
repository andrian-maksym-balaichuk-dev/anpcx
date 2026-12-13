cmake_minimum_required(VERSION 3.25)

project(
    anpcx
    VERSION 0.1.0
    DESCRIPTION "Zero-migration driver for C and C++ builds."
    LANGUAGES CXX
)

if(WIN32 AND NOT ANPCX_ALLOW_UNSUPPORTED_PLATFORM)
    message(FATAL_ERROR "Anpcx does not support Windows yet: src/platform has POSIX sources only.")
endif()

set_property(GLOBAL PROPERTY USE_FOLDERS ON)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(BUILD_TESTING "Enable testing for this project." ${PROJECT_IS_TOP_LEVEL})
option(ANPCX_BUILD_TESTS "Build the Anpcx test suite." ${PROJECT_IS_TOP_LEVEL})
option(ANPCX_BUILD_BENCHMARKS "Build the Anpcx benchmarks." ${PROJECT_IS_TOP_LEVEL})
option(ANPCX_WARNINGS_AS_ERRORS "Treat warnings as errors in Anpcx's own targets." OFF)
option(ANPCX_ENABLE_SANITIZERS "Build with AddressSanitizer and UBSan." OFF)
option(ANPCX_ENABLE_COVERAGE "Add the anpcx_coverage target (Clang only)." OFF)
option(ANPCX_ENABLE_CLANG_TIDY "Run clang-tidy on Anpcx's own targets." OFF)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(ProjectOptions)
include(Dependencies)

add_subdirectory(src)

if(ANPCX_BUILD_TESTS AND BUILD_TESTING)
    enable_testing()
    add_subdirectory(tests)
endif()

if(ANPCX_BUILD_BENCHMARKS)
    add_subdirectory(benchmarks)
endif()
