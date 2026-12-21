anpcx_add_module(xcode Xcode.cpp)
target_link_libraries(anpcx_xcode PUBLIC anpcx::build)
anpcx_register_component(CATEGORY system TYPE XcodeSystem
    HEADER build/systems/xcode/Xcode.h TARGET anpcx_xcode)
