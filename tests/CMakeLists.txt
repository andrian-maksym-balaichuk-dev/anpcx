include(GoogleTest)

find_package(GTest CONFIG QUIET)
if(NOT GTest_FOUND)
    include(FetchContent)
    message(STATUS "GTest was not found. Fetching GoogleTest v1.17.0.")
    set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
    set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(
        googletest
        URL https://github.com/google/googletest/archive/refs/tags/v1.17.0.zip
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
        SYSTEM
    )
    FetchContent_MakeAvailable(googletest)
    # GoogleTest builds itself with warnings as errors on Windows; Clang 21+ rejects one of its own casts.
    if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang" AND CMAKE_CXX_COMPILER_VERSION VERSION_GREATER_EQUAL 21)
        target_compile_options(gtest PRIVATE -Wno-character-conversion)
        target_compile_options(gtest_main PRIVATE -Wno-character-conversion)
    endif()
endif()

if(WIN32)
    find_program(ANPCX_SH sh HINTS "$ENV{ProgramFiles}/Git/bin" REQUIRED)
    add_executable(anpcx_fake_tool fixtures/FakeTool.cpp)
    target_link_libraries(anpcx_fake_tool PRIVATE anpcx_platform)
    target_compile_definitions(anpcx_fake_tool PRIVATE "ANPCX_SH=\"${ANPCX_SH}\"")
    anpcx_configure_target(anpcx_fake_tool)
endif()

# One binary per <Unit>Test.cpp; a new file is picked up on the next build.
file(GLOB_RECURSE test_sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/unit/*Test.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/contract/*Test.cpp")
set(test_targets)
foreach(test_source IN LISTS test_sources)
    get_filename_component(test_name ${test_source} NAME_WE)
    add_executable(${test_name} ${test_source})
    target_link_libraries(${test_name} PRIVATE anpcx_cli nlohmann_json::nlohmann_json GTest::gtest_main)
    target_include_directories(${test_name} PRIVATE fixtures)
    anpcx_configure_target(${test_name})
    if(WIN32)
        add_dependencies(${test_name} anpcx_fake_tool)
        target_compile_definitions(${test_name} PRIVATE "ANPCX_FAKE_TOOL=\"$<TARGET_FILE:anpcx_fake_tool>\"")
    endif()
    set(test_label unit)
    if(test_source MATCHES "/tests/contract/")
        set(test_label contract)
    endif()
    gtest_discover_tests(${test_name} TEST_PREFIX "anpcx." DISCOVERY_TIMEOUT 60 PROPERTIES LABELS ${test_label})
    list(APPEND test_targets ${test_name})
endforeach()

# Black-box tests in Python, the same on every system. They need `python3 -m pip install pytest`.
find_program(ANPCX_PYTHON NAMES python3 python REQUIRED) # the one on PATH, where pytest was installed
add_test(NAME anpcx.Architecture COMMAND ${ANPCX_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/architecture.py)
add_test(NAME anpcx.SupportTable COMMAND ${ANPCX_PYTHON} ${PROJECT_SOURCE_DIR}/tools/support_table.py $<TARGET_FILE:anpcx_app> --check)
add_test(NAME anpcx.BenchmarkReport COMMAND ${ANPCX_PYTHON} -B ${CMAKE_CURRENT_SOURCE_DIR}/benchmark_report.py)
add_test(NAME anpcx.Roadmap COMMAND ${ANPCX_PYTHON} -B ${PROJECT_SOURCE_DIR}/tools/roadmap_progress.py ${PROJECT_SOURCE_DIR}/docs/ROADMAP.md)
add_test(NAME anpcx.EndToEnd COMMAND ${ANPCX_PYTHON} -m pytest -q -p no:cacheprovider ${CMAKE_CURRENT_SOURCE_DIR}/end_to_end)
add_test(NAME anpcx.Integration COMMAND ${ANPCX_PYTHON} -m pytest -q -p no:cacheprovider ${CMAKE_CURRENT_SOURCE_DIR}/integration)
set_tests_properties(anpcx.Architecture anpcx.SupportTable anpcx.BenchmarkReport anpcx.Roadmap
    PROPERTIES LABELS contract)
set_tests_properties(anpcx.EndToEnd PROPERTIES LABELS end_to_end)
set_tests_properties(anpcx.Integration PROPERTIES LABELS integration)
set_tests_properties(anpcx.EndToEnd anpcx.Integration PROPERTIES
    TIMEOUT 600 ENVIRONMENT "ANPCX_BIN=$<TARGET_FILE:anpcx_app>;PYTHONDONTWRITEBYTECODE=1")

if(ANPCX_ENABLE_COVERAGE)
    find_program(ANPCX_LLVM_PROFDATA llvm-profdata HINTS /opt/homebrew/opt/llvm/bin REQUIRED)
    find_program(ANPCX_LLVM_COV llvm-cov HINTS /opt/homebrew/opt/llvm/bin REQUIRED)

    # The end-to-end script runs the executable, so it counts too.
    set(coverage_objects)
    foreach(test_target IN LISTS test_targets)
        list(APPEND coverage_objects -object $<TARGET_FILE:${test_target}>)
    endforeach()

    set(coverage_dir "${PROJECT_BINARY_DIR}/coverage")
    add_custom_target(anpcx_coverage
        COMMAND ${CMAKE_COMMAND} -E rm -rf ${coverage_dir}
        COMMAND ${CMAKE_COMMAND} -E env LLVM_PROFILE_FILE=${coverage_dir}/%m-%p.profraw
                ${CMAKE_CTEST_COMMAND} --output-on-failure --test-dir ${PROJECT_BINARY_DIR}
        # A shell expands the glob; CMake does not.
        COMMAND sh -c "\"$0\" merge -sparse \"$1\"/*.profraw -o \"$1\"/tests.profdata"
                ${ANPCX_LLVM_PROFDATA} ${coverage_dir}
        # llvm-cov takes the first binary positionally and the rest as -object.
        COMMAND ${ANPCX_LLVM_COV} report $<TARGET_FILE:anpcx_app> ${coverage_objects}
                -instr-profile=${coverage_dir}/tests.profdata
                -ignore-filename-regex=/_deps/ -ignore-filename-regex=/tests/
        DEPENDS ${test_targets} anpcx_app
        VERBATIM
    )
endif()
