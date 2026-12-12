anpcx_add_module(workspace Project.cpp)
target_link_libraries(anpcx_workspace PUBLIC anpcx::config PRIVATE anpcx::artifact)
