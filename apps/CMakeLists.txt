# The CLI is a library so tests can call it; Main.cpp only converts argv and reports errors.
add_library(anpcx_cli anpcx/Options.cpp anpcx/Commands.cpp anpcx/Report.cpp)
target_include_directories(anpcx_cli PUBLIC anpcx)
target_compile_definitions(anpcx_cli PRIVATE ANPCX_VERSION="${PROJECT_VERSION}")
target_link_libraries(anpcx_cli PUBLIC anpcx::build PRIVATE nlohmann_json::nlohmann_json)
anpcx_configure_target(anpcx_cli)

add_executable(anpcx_app anpcx/Main.cpp)
set_target_properties(anpcx_app PROPERTIES OUTPUT_NAME anpcx)
target_link_libraries(anpcx_app PRIVATE anpcx_cli)
anpcx_configure_target(anpcx_app)
install(TARGETS anpcx_app)
