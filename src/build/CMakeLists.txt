anpcx_add_module(build Executables.cpp Definition.cpp Programs.cpp)
target_link_libraries(anpcx_build PUBLIC anpcx::package anpcx::workspace anpcx::platform anpcx::generator anpcx::acceleration)

add_subdirectory(systems/cmake)
add_subdirectory(systems/meson)
add_subdirectory(systems/direct)
add_subdirectory(systems/qmake)
add_subdirectory(systems/make)
add_subdirectory(systems/ninja)
