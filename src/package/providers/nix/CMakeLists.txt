anpcx_add_module(nix Nix.cpp)
target_link_libraries(anpcx_nix PUBLIC anpcx::package PRIVATE anpcx::platform anpcx::prefix nlohmann_json::nlohmann_json)
anpcx_register_component(CATEGORY provider TYPE NixProvider
    HEADER package/providers/nix/Nix.h TARGET anpcx_nix)
