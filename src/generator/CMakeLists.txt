add_library(anpcx_generator INTERFACE)
add_library(anpcx::generator ALIAS anpcx_generator)
target_link_libraries(anpcx_generator INTERFACE anpcx::core)
target_include_directories(anpcx_generator INTERFACE "${PROJECT_SOURCE_DIR}/src")

add_subdirectory(generators/ninja)
add_subdirectory(generators/makefiles)
add_subdirectory(generators/native)
