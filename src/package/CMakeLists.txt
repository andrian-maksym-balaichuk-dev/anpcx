anpcx_add_module(conan providers/conan/Conan.cpp)
target_link_libraries(anpcx_conan PUBLIC anpcx::platform PRIVATE nlohmann_json::nlohmann_json)

anpcx_add_module(vcpkg providers/vcpkg/Vcpkg.cpp)
target_link_libraries(anpcx_vcpkg PUBLIC anpcx::platform)
