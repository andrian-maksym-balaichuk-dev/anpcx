add_library(anpcx_clangcl INTERFACE)
target_link_libraries(anpcx_clangcl INTERFACE anpcx::toolchain)
anpcx_register_component(CATEGORY compiler TYPE ClangCl
    HEADER toolchain/compilers/clangcl/ClangCl.h TARGET anpcx_clangcl)
