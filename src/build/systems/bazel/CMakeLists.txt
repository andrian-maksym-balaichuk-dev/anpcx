anpcx_add_module(bazel Bazel.cpp)
target_link_libraries(anpcx_bazel PUBLIC anpcx::build)
anpcx_register_component(CATEGORY system TYPE BazelSystem
    HEADER build/systems/bazel/Bazel.h TARGET anpcx_bazel)
