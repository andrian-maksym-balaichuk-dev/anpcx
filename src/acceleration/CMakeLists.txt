add_library(anpcx_acceleration INTERFACE)
add_library(anpcx::acceleration ALIAS anpcx_acceleration)
target_link_libraries(anpcx_acceleration INTERFACE anpcx::core)
target_include_directories(anpcx_acceleration INTERFACE "${PROJECT_SOURCE_DIR}/src")

add_subdirectory(caches/ccache)
add_subdirectory(caches/sccache)
add_subdirectory(caches/distcc)
