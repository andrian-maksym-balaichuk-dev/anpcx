anpcx_add_module(qmake Qmake.cpp)
target_link_libraries(anpcx_qmake PUBLIC anpcx::build)
anpcx_register_component(CATEGORY system TYPE QmakeSystem
    HEADER build/systems/qmake/Qmake.h TARGET anpcx_qmake)
