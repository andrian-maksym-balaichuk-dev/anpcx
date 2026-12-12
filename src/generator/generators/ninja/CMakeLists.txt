anpcx_add_module(ninja Ninja.cpp NinjaLog.cpp)
target_link_libraries(anpcx_ninja PUBLIC anpcx::generator)
anpcx_register_component(CATEGORY generator TYPE NinjaGenerator
    HEADER generator/generators/ninja/Ninja.h TARGET anpcx_ninja)
anpcx_register_component(CATEGORY generator TYPE NinjaMultiGenerator
    HEADER generator/generators/ninja/Ninja.h TARGET anpcx_ninja)
