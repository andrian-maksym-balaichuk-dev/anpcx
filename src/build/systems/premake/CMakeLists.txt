anpcx_add_module(premake Premake.cpp)
target_link_libraries(anpcx_premake PUBLIC anpcx::build)
anpcx_register_component(CATEGORY system TYPE PremakeSystem
    HEADER build/systems/premake/Premake.h TARGET anpcx_premake)
