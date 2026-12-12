anpcx_add_module(ccache Ccache.cpp)
target_link_libraries(anpcx_ccache PUBLIC anpcx::acceleration)
anpcx_register_component(CATEGORY cache TYPE Ccache
    HEADER acceleration/caches/ccache/Ccache.h TARGET anpcx_ccache)
