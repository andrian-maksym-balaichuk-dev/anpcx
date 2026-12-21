add_library(anpcx_tool_doxygen INTERFACE)
target_link_libraries(anpcx_tool_doxygen INTERFACE anpcx::tool)
anpcx_register_component(CATEGORY tool TYPE DoxygenTool
    HEADER tool/tools/doxygen/Doxygen.h TARGET anpcx_tool_doxygen)
