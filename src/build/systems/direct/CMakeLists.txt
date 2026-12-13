anpcx_add_module(direct Script.cpp Inputs.cpp)
target_link_libraries(anpcx_direct
    PUBLIC anpcx::build
    PRIVATE anpcx::artifact anpcx::toolchain nlohmann_json::nlohmann_json)
anpcx_register_component(CATEGORY system TYPE DirectSystem
    HEADER build/systems/direct/Script.h TARGET anpcx_direct)
