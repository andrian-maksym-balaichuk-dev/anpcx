add_library(anpcx_tool_clang_format INTERFACE)
target_link_libraries(anpcx_tool_clang_format INTERFACE anpcx::tool)
anpcx_register_component(CATEGORY tool TYPE ClangFormatTool
    HEADER tool/tools/clang-format/ClangFormat.h TARGET anpcx_tool_clang_format)
