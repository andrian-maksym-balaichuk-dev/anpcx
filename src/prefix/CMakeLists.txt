anpcx_add_module(prefix Prefix.cpp)
    target_link_libraries(anpcx_prefix PUBLIC anpcx::package PRIVATE anpcx::platform nlohmann_json::nlohmann_json)
