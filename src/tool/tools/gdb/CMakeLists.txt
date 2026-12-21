add_library(anpcx_tool_gdb INTERFACE)
target_link_libraries(anpcx_tool_gdb INTERFACE anpcx::tool)
anpcx_register_component(CATEGORY tool TYPE GdbTool
    HEADER tool/tools/gdb/Gdb.h TARGET anpcx_tool_gdb)
