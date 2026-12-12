add_executable(anpcx_benchmarks scenarios/AnpcxBenchmarks.cpp)
target_link_libraries(anpcx_benchmarks PRIVATE anpcx::platform)
anpcx_configure_target(anpcx_benchmarks)

set(ANPCX_BENCHMARK_PROJECT "" CACHE PATH "CMake project the anpcx_run_benchmarks target times")

add_custom_target(anpcx_run_benchmarks
    COMMAND anpcx_benchmarks $<TARGET_FILE:anpcx_app> "${ANPCX_BENCHMARK_PROJECT}"
    USES_TERMINAL
)
add_dependencies(anpcx_run_benchmarks anpcx_app)
