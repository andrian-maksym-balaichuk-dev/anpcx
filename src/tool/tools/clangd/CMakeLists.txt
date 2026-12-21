add_library(anpcx_tool_clangd INTERFACE)
target_link_libraries(anpcx_tool_clangd INTERFACE anpcx::tool)
anpcx_register_component(CATEGORY tool TYPE ClangdTool
    HEADER tool/tools/clangd/Clangd.h TARGET anpcx_tool_clangd)
