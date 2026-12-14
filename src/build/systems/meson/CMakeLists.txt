anpcx_add_module(meson Meson.cpp Project.cpp)
target_link_libraries(anpcx_meson PUBLIC anpcx::build PRIVATE nlohmann_json::nlohmann_json)
anpcx_register_component(CATEGORY system TYPE MesonSystem
    HEADER build/systems/meson/Meson.h TARGET anpcx_meson)
