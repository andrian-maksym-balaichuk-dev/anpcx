add_library(anpcx_tool_cppcheck INTERFACE)
target_link_libraries(anpcx_tool_cppcheck INTERFACE anpcx::tool)
anpcx_register_component(CATEGORY tool TYPE CppcheckTool
    HEADER tool/tools/cppcheck/Cppcheck.h TARGET anpcx_tool_cppcheck)
