if(APPLE)
    set(host_toolchain apple)
else()
    set(host_toolchain generic)
endif()
anpcx_add_module(toolchain Compiler.cpp Makefile.cpp drivers/gnu/GnuDriver.cpp drivers/msvc/MsvcDriver.cpp
    ${host_toolchain}/HostToolchain.cpp)
target_link_libraries(anpcx_toolchain PUBLIC anpcx::platform PRIVATE nlohmann_json::nlohmann_json)
# Registration order is identification order, the most specific first, and the order they are looked for in.
add_subdirectory(compilers/appleclang)
add_subdirectory(compilers/msvc)
add_subdirectory(compilers/clangcl)
add_subdirectory(compilers/clang)
add_subdirectory(compilers/gcc)
