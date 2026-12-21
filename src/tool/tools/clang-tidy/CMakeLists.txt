add_library(anpcx_tool_clang_tidy INTERFACE)
target_link_libraries(anpcx_tool_clang_tidy INTERFACE anpcx::tool)
anpcx_register_component(CATEGORY tool TYPE ClangTidyTool
    HEADER tool/tools/clang-tidy/ClangTidy.h TARGET anpcx_tool_clang_tidy)
