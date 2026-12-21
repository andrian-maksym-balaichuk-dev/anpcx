add_library(anpcx_buildcache INTERFACE)
target_link_libraries(anpcx_buildcache INTERFACE anpcx::acceleration)
anpcx_register_component(CATEGORY cache TYPE Buildcache
    HEADER acceleration/caches/buildcache/Buildcache.h TARGET anpcx_buildcache)
