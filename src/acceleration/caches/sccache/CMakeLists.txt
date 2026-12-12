add_library(anpcx_sccache INTERFACE)
target_link_libraries(anpcx_sccache INTERFACE anpcx::acceleration)
anpcx_register_component(CATEGORY cache TYPE Sccache
    HEADER acceleration/caches/sccache/Sccache.h TARGET anpcx_sccache)
