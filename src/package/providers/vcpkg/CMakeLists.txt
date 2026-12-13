anpcx_add_module(vcpkg Vcpkg.cpp)
target_link_libraries(anpcx_vcpkg PUBLIC anpcx::package PRIVATE anpcx::platform anpcx::toolchain nlohmann_json::nlohmann_json)
anpcx_register_component(CATEGORY provider TYPE VcpkgProvider
    HEADER package/providers/vcpkg/Vcpkg.h TARGET anpcx_vcpkg)
