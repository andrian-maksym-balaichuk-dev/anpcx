anpcx_add_module(config Manifest.cpp)
target_link_libraries(anpcx_config
    PUBLIC anpcx::core anpcx::acceleration nlohmann_json::nlohmann_json
    PRIVATE tomlplusplus::tomlplusplus)
