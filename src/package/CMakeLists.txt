# The contract is headers only; each provider is its own library.
add_library(anpcx_package INTERFACE)
add_library(anpcx::package ALIAS anpcx_package)
target_link_libraries(anpcx_package INTERFACE anpcx::config)
target_include_directories(anpcx_package INTERFACE "${PROJECT_SOURCE_DIR}/src")

add_subdirectory(providers/conan)
add_subdirectory(providers/vcpkg)
add_subdirectory(providers/pkgconfig)
add_subdirectory(providers/nix)
add_subdirectory(providers/spack)
add_subdirectory(providers/xrepo)
add_subdirectory(providers/pixi)
add_subdirectory(providers/conda)
