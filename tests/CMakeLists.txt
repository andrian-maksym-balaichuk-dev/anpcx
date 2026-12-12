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
endif()

# One binary per <Unit>Test.cpp; a new file is picked up on the next build.
file(GLOB_RECURSE test_sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*Test.cpp")
foreach(test_source IN LISTS test_sources)
    get_filename_component(test_name ${test_source} NAME_WE)
    add_executable(${test_name} ${test_source})
    target_link_libraries(${test_name} PRIVATE anpcx::core GTest::gtest_main)
    anpcx_configure_target(${test_name})
    gtest_discover_tests(${test_name} TEST_PREFIX "anpcx." DISCOVERY_TIMEOUT 60)
endforeach()

add_test(NAME anpcx.EndToEnd COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/e2e.sh $<TARGET_FILE:anpcx_app>)
set_tests_properties(anpcx.EndToEnd PROPERTIES TIMEOUT 600)
