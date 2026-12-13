add_library(anpcx_appleclang INTERFACE)
target_link_libraries(anpcx_appleclang INTERFACE anpcx::toolchain)
anpcx_register_component(CATEGORY compiler TYPE AppleClang
    HEADER toolchain/compilers/appleclang/AppleClang.h TARGET anpcx_appleclang)
