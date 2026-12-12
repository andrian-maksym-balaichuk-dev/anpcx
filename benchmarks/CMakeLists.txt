add_executable(cx_benchmarks CxBenchmarks.cpp)
target_link_libraries(cx_benchmarks PRIVATE cx::system)
cx_configure_target(cx_benchmarks)

set(CX_BENCHMARK_PROJECT "" CACHE PATH "CMake project the cx_run_benchmarks target times")

add_custom_target(cx_run_benchmarks
    COMMAND cx_benchmarks $<TARGET_FILE:cx_app> "${CX_BENCHMARK_PROJECT}"
    USES_TERMINAL
)
add_dependencies(cx_run_benchmarks cx_app)
