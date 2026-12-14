anpcx_add_module(config Manifest.cpp)
target_link_libraries(anpcx_config
    PUBLIC anpcx::core anpcx::acceleration nlohmann_json::nlohmann_json
    PRIVATE tomlplusplus::tomlplusplus)
# A parse error is a value here, and nothing is written back through the library.
target_compile_definitions(anpcx_config PRIVATE TOML_EXCEPTIONS=0 TOML_ENABLE_FORMATTERS=0)
