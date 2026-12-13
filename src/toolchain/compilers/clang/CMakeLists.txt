add_library(anpcx_clang INTERFACE)
target_link_libraries(anpcx_clang INTERFACE anpcx::toolchain)
anpcx_register_component(CATEGORY compiler TYPE Clang
    HEADER toolchain/compilers/clang/Clang.h TARGET anpcx_clang)
