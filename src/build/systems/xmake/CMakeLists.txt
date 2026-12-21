anpcx_add_module(xmake Xmake.cpp)
target_link_libraries(anpcx_xmake PUBLIC anpcx::build)
anpcx_register_component(CATEGORY system TYPE XmakeSystem
    HEADER build/systems/xmake/Xmake.h TARGET anpcx_xmake)
