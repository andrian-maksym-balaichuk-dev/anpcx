anpcx_add_module(workspace Import.cpp Project.cpp)
target_link_libraries(anpcx_workspace PUBLIC anpcx::config PRIVATE anpcx::artifact)
