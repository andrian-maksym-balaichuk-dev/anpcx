# The CLI is a library so tests can call it; Main.cpp only converts argv and reports errors.
add_library(anpcx_cli Options.cpp Commands.cpp Report.cpp Tree.cpp ToolCommands.cpp BenchCommand.cpp)
target_include_directories(anpcx_cli PUBLIC "${PROJECT_SOURCE_DIR}/src")
# The public half of the key releases are signed with; `self update` trusts nothing without it.
set(ANPCX_RELEASE_KEY "$ENV{ANPCX_RELEASE_KEY}" CACHE STRING "ssh public key that release checksums are signed with")
string(TOLOWER "${CMAKE_SYSTEM_NAME}-${CMAKE_SYSTEM_PROCESSOR}" anpcx_platform_name)
target_compile_definitions(anpcx_cli PRIVATE
    ANPCX_VERSION="${PROJECT_VERSION}"
    ANPCX_PACKAGE_PLATFORM="${anpcx_platform_name}"
    ANPCX_RELEASE_KEY="${ANPCX_RELEASE_KEY}")
target_link_libraries(anpcx_cli
    PUBLIC anpcx::application
    PRIVATE anpcx::composition anpcx::artifact nlohmann_json::nlohmann_json)
anpcx_configure_target(anpcx_cli)

add_executable(anpcx_app Main.cpp)
set_target_properties(anpcx_app PROPERTIES OUTPUT_NAME anpcx RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/bin")
target_link_libraries(anpcx_app PRIVATE anpcx_cli)
anpcx_configure_target(anpcx_app)
install(TARGETS anpcx_app)
