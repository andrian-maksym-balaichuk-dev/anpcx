anpcx_add_module(buck2 Buck2.cpp)
target_link_libraries(anpcx_buck2 PUBLIC anpcx::build)
anpcx_register_component(CATEGORY system TYPE Buck2System
    HEADER build/systems/buck2/Buck2.h TARGET anpcx_buck2)
