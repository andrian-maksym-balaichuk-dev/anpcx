anpcx_add_module(gn Gn.cpp)
target_link_libraries(anpcx_gn PUBLIC anpcx::build)
anpcx_register_component(CATEGORY system TYPE GnSystem
    HEADER build/systems/gn/Gn.h TARGET anpcx_gn)
