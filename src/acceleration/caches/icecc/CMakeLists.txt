add_library(anpcx_icecc INTERFACE)
target_link_libraries(anpcx_icecc INTERFACE anpcx::acceleration)
anpcx_register_component(CATEGORY cache TYPE Icecc
    HEADER acceleration/caches/icecc/Icecc.h TARGET anpcx_icecc)
