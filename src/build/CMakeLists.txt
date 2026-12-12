# The backends and the workspace still depend on each other: one target until they share an interface.
anpcx_add_module(build
    ../workspace/Project.cpp
    backends/cmake/Build.cpp
    backends/cmake/FileApi.cpp
    backends/meson/Meson.cpp
    backends/direct/Script.cpp)
target_link_libraries(anpcx_build
    PUBLIC anpcx::config anpcx::diagnostics anpcx::conan anpcx::vcpkg
    PRIVATE nlohmann_json::nlohmann_json)
