# Dependency direction: core <- system <- package <- build. core does no I/O.
function(anpcx_add_module module)
    add_library(anpcx_${module} ${ARGN})
    add_library(anpcx::${module} ALIAS anpcx_${module})
    target_include_directories(anpcx_${module} PUBLIC ${PROJECT_SOURCE_DIR}/include)
    target_compile_features(anpcx_${module} PUBLIC cxx_std_23)
    anpcx_configure_target(anpcx_${module})
endfunction()

anpcx_add_module(core core/Sha256.cpp core/Manifest.cpp core/NinjaLog.cpp core/Text.cpp core/Makefile.cpp)

anpcx_add_module(system system/Process.cpp system/FileSystem.cpp)
target_link_libraries(anpcx_system PUBLIC anpcx::core)

anpcx_add_module(package package/Conan.cpp package/Vcpkg.cpp)
target_link_libraries(anpcx_package PUBLIC anpcx::system PRIVATE nlohmann_json::nlohmann_json)

anpcx_add_module(build build/Project.cpp build/Build.cpp build/FileApi.cpp build/Script.cpp build/Meson.cpp)
target_include_directories(anpcx_build PRIVATE build)
target_link_libraries(anpcx_build PUBLIC anpcx::package PRIVATE nlohmann_json::nlohmann_json)
