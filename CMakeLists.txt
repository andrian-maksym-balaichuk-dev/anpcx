cmake_minimum_required(VERSION 3.25)

project(
    cx
    VERSION 0.1.0
    DESCRIPTION "Zero-migration driver for C and C++ builds."
    LANGUAGES CXX
)

if(WIN32)
    message(FATAL_ERROR "CX does not support Windows yet: src/system is POSIX only.")
endif()

set_property(GLOBAL PROPERTY USE_FOLDERS ON)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(BUILD_TESTING "Enable testing for this project." ${PROJECT_IS_TOP_LEVEL})
option(CX_BUILD_TESTS "Build the CX test suite." ${PROJECT_IS_TOP_LEVEL})
option(CX_BUILD_BENCHMARKS "Build the CX benchmarks." ${PROJECT_IS_TOP_LEVEL})
option(CX_WARNINGS_AS_ERRORS "Treat warnings as errors in CX's own targets." OFF)
option(CX_ENABLE_SANITIZERS "Build with AddressSanitizer and UBSan." OFF)
option(CX_ENABLE_CLANG_TIDY "Run clang-tidy on CX's own targets." OFF)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(ProjectOptions)
include(Dependencies)

add_subdirectory(src)
add_subdirectory(apps)

if(CX_BUILD_TESTS AND BUILD_TESTING)
    enable_testing()
    add_subdirectory(tests)
endif()

if(CX_BUILD_BENCHMARKS)
    add_subdirectory(benchmarks)
endif()
