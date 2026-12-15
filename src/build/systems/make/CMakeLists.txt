anpcx_add_module(make Make.cpp)
target_link_libraries(anpcx_make PUBLIC anpcx::build)
anpcx_register_component(CATEGORY system TYPE MakeSystem
    HEADER build/systems/make/Make.h TARGET anpcx_make)
