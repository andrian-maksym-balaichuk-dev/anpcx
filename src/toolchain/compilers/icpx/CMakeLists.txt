add_library(anpcx_icpx INTERFACE)
target_link_libraries(anpcx_icpx INTERFACE anpcx::toolchain)
anpcx_register_component(CATEGORY compiler TYPE Icpx
    HEADER toolchain/compilers/icpx/Icpx.h TARGET anpcx_icpx)
