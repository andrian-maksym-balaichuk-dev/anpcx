add_library(anpcx_tool_lldb INTERFACE)
target_link_libraries(anpcx_tool_lldb INTERFACE anpcx::tool)
anpcx_register_component(CATEGORY tool TYPE LldbTool
    HEADER tool/tools/lldb/Lldb.h TARGET anpcx_tool_lldb)
