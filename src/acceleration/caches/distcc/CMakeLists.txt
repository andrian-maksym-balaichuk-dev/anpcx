add_library(anpcx_distcc INTERFACE)
target_link_libraries(anpcx_distcc INTERFACE anpcx::acceleration)
anpcx_register_component(CATEGORY cache TYPE Distcc
    HEADER acceleration/caches/distcc/Distcc.h TARGET anpcx_distcc)
