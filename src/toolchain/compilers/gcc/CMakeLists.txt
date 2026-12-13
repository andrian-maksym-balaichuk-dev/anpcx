add_library(anpcx_gcc INTERFACE)
target_link_libraries(anpcx_gcc INTERFACE anpcx::toolchain)
anpcx_register_component(CATEGORY compiler TYPE Gcc
    HEADER toolchain/compilers/gcc/Gcc.h TARGET anpcx_gcc)
