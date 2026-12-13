anpcx_add_module(cmake Build.cpp Preset.cpp FileApi.cpp Project.cpp)
target_link_libraries(anpcx_cmake
    PUBLIC anpcx::build
    PRIVATE nlohmann_json::nlohmann_json)
anpcx_register_component(CATEGORY system TYPE CMakeSystem
    HEADER build/systems/cmake/Build.h TARGET anpcx_cmake)
