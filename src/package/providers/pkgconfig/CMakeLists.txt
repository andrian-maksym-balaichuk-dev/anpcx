anpcx_add_module(pkgconfig PkgConfig.cpp)
target_link_libraries(anpcx_pkgconfig PUBLIC anpcx::package PRIVATE anpcx::platform nlohmann_json::nlohmann_json)
anpcx_register_component(CATEGORY provider TYPE PkgConfigProvider
    HEADER package/providers/pkgconfig/PkgConfig.h TARGET anpcx_pkgconfig)
