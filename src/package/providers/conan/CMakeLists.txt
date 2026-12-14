anpcx_add_module(conan Conan.cpp Compatibility.cpp Conflict.cpp Graph.cpp)
target_link_libraries(anpcx_conan
    PUBLIC anpcx::package
    PRIVATE anpcx::artifact anpcx::toolchain nlohmann_json::nlohmann_json)
anpcx_register_component(CATEGORY provider TYPE ConanProvider
    HEADER package/providers/conan/Conan.h TARGET anpcx_conan)
