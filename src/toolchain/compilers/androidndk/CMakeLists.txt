add_library(anpcx_androidndk INTERFACE)
target_link_libraries(anpcx_androidndk INTERFACE anpcx::toolchain)
anpcx_register_component(CATEGORY compiler TYPE AndroidNdk
    HEADER toolchain/compilers/androidndk/AndroidNdk.h TARGET anpcx_androidndk)
