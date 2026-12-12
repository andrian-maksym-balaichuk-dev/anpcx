anpcx_add_module(vcpkg Vcpkg.cpp)
target_link_libraries(anpcx_vcpkg PUBLIC anpcx::package PRIVATE anpcx::platform)
anpcx_register_component(CATEGORY provider TYPE VcpkgProvider
    HEADER package/providers/vcpkg/Vcpkg.h TARGET anpcx_vcpkg)
