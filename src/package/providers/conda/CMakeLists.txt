anpcx_add_module(conda Conda.cpp)
target_link_libraries(anpcx_conda PUBLIC anpcx::package PRIVATE anpcx::platform anpcx::prefix nlohmann_json::nlohmann_json)
anpcx_register_component(CATEGORY provider TYPE CondaProvider
    HEADER package/providers/conda/Conda.h TARGET anpcx_conda)
