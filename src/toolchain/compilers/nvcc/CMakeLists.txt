add_library(anpcx_nvcc INTERFACE)
target_link_libraries(anpcx_nvcc INTERFACE anpcx::toolchain)
anpcx_register_component(CATEGORY compiler TYPE Nvcc
    HEADER toolchain/compilers/nvcc/Nvcc.h TARGET anpcx_nvcc)
