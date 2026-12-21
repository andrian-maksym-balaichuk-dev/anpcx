anpcx_add_module(scons Scons.cpp)
target_link_libraries(anpcx_scons PUBLIC anpcx::build)
anpcx_register_component(CATEGORY system TYPE SconsSystem
    HEADER build/systems/scons/Scons.h TARGET anpcx_scons)
