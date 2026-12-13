add_library(anpcx_msvc INTERFACE)
target_link_libraries(anpcx_msvc INTERFACE anpcx::toolchain)
anpcx_register_component(CATEGORY compiler TYPE Msvc
    HEADER toolchain/compilers/msvc/Msvc.h TARGET anpcx_msvc)
