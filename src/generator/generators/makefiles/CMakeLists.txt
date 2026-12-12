add_library(anpcx_makefiles INTERFACE)
target_link_libraries(anpcx_makefiles INTERFACE anpcx::generator)
anpcx_register_component(CATEGORY generator TYPE MakefilesGenerator
    HEADER generator/generators/makefiles/Makefiles.h TARGET anpcx_makefiles)
