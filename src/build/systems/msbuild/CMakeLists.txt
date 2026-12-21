anpcx_add_module(msbuild Msbuild.cpp)
target_link_libraries(anpcx_msbuild PUBLIC anpcx::build)
anpcx_register_component(CATEGORY system TYPE MsbuildSystem
    HEADER build/systems/msbuild/Msbuild.h TARGET anpcx_msbuild)
