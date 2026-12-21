add_library(anpcx_tool_cdb INTERFACE)
target_link_libraries(anpcx_tool_cdb INTERFACE anpcx::tool)
anpcx_register_component(CATEGORY tool TYPE CdbTool
    HEADER tool/tools/cdb/Cdb.h TARGET anpcx_tool_cdb)
