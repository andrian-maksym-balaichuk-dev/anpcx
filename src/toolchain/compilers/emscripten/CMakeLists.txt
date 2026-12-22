add_library(anpcx_emscripten INTERFACE)
target_link_libraries(anpcx_emscripten INTERFACE anpcx::toolchain)
anpcx_register_component(CATEGORY compiler TYPE Emscripten
    HEADER toolchain/compilers/emscripten/Emscripten.h TARGET anpcx_emscripten)
