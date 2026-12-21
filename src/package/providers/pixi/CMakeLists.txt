anpcx_add_module(pixi Pixi.cpp)
target_link_libraries(anpcx_pixi PUBLIC anpcx::package PRIVATE anpcx::platform anpcx::prefix nlohmann_json::nlohmann_json)
anpcx_register_component(CATEGORY provider TYPE PixiProvider
    HEADER package/providers/pixi/Pixi.h TARGET anpcx_pixi)
