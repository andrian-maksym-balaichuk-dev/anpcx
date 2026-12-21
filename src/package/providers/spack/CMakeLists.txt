anpcx_add_module(spack Spack.cpp)
target_link_libraries(anpcx_spack PUBLIC anpcx::package PRIVATE anpcx::platform anpcx::prefix nlohmann_json::nlohmann_json)
anpcx_register_component(CATEGORY provider TYPE SpackProvider
    HEADER package/providers/spack/Spack.h TARGET anpcx_spack)
