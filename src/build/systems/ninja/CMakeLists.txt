anpcx_add_module(ninja_build Ninja.cpp)
target_link_libraries(anpcx_ninja_build PUBLIC anpcx::build)
anpcx_register_component(CATEGORY system TYPE NinjaSystem
    HEADER build/systems/ninja/Ninja.h TARGET anpcx_ninja_build)
