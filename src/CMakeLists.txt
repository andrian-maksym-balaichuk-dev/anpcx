# Dependency direction: core <- config, diagnostics, platform <- package <- workspace, build <- cli.
# core does no I/O. Headers are included by their path under src/, e.g. <core/Error.h>.
function(anpcx_add_module module)
    add_library(anpcx_${module} ${ARGN})
    add_library(anpcx::${module} ALIAS anpcx_${module})
    target_include_directories(anpcx_${module} PUBLIC "${PROJECT_SOURCE_DIR}/src")
    target_compile_features(anpcx_${module} PUBLIC cxx_std_23)
    anpcx_configure_target(anpcx_${module})
endfunction()

add_subdirectory(core)
add_subdirectory(config)
add_subdirectory(diagnostics)
add_subdirectory(platform)
add_subdirectory(package)
add_subdirectory(build)
add_subdirectory(cli)
