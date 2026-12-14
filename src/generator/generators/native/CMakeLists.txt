add_library(anpcx_native_generators INTERFACE)
target_link_libraries(anpcx_native_generators INTERFACE anpcx::generator)
foreach(generator IN ITEMS XcodeGenerator VisualStudioGenerator NMakeGenerator MinGwGenerator)
    anpcx_register_component(CATEGORY generator TYPE ${generator}
        HEADER generator/generators/native/Native.h TARGET anpcx_native_generators)
endforeach()
