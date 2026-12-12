anpcx_add_module(platform posix/Process.cpp posix/FileSystem.cpp)
target_link_libraries(anpcx_platform PUBLIC anpcx::core)
