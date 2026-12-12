# Dependency direction: core <- system <- package <- build. core does no I/O.
function(cx_add_module module)
    add_library(cx_${module} ${ARGN})
    add_library(cx::${module} ALIAS cx_${module})
    target_include_directories(cx_${module} PUBLIC ${PROJECT_SOURCE_DIR}/include)
    target_compile_features(cx_${module} PUBLIC cxx_std_23)
    cx_configure_target(cx_${module})
endfunction()

cx_add_module(core core/Sha256.cpp core/Manifest.cpp core/NinjaLog.cpp core/Text.cpp)

cx_add_module(system system/Process.cpp system/FileSystem.cpp)
target_link_libraries(cx_system PUBLIC cx::core)

cx_add_module(package package/Conan.cpp)
target_link_libraries(cx_package PUBLIC cx::system PRIVATE nlohmann_json::nlohmann_json)

cx_add_module(build build/Project.cpp build/Build.cpp build/FileApi.cpp)
target_link_libraries(cx_build PUBLIC cx::package PRIVATE nlohmann_json::nlohmann_json)
