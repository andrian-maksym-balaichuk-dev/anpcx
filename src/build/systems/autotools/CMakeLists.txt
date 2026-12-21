anpcx_add_module(autotools Autotools.cpp)
target_link_libraries(anpcx_autotools PUBLIC anpcx::build)
anpcx_register_component(CATEGORY system TYPE AutotoolsSystem
    HEADER build/systems/autotools/Autotools.h TARGET anpcx_autotools)
