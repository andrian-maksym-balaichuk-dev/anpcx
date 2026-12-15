add_library(anpcx_tool INTERFACE)
add_library(anpcx::tool ALIAS anpcx_tool)
target_link_libraries(anpcx_tool INTERFACE anpcx::core)
target_include_directories(anpcx_tool INTERFACE "${PROJECT_SOURCE_DIR}/src")
