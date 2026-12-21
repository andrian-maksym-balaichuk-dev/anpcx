anpcx_add_module(xrepo Xrepo.cpp)
target_link_libraries(anpcx_xrepo PUBLIC anpcx::package PRIVATE anpcx::platform anpcx::prefix nlohmann_json::nlohmann_json)
anpcx_register_component(CATEGORY provider TYPE XrepoProvider
    HEADER package/providers/xrepo/Xrepo.h TARGET anpcx_xrepo)
