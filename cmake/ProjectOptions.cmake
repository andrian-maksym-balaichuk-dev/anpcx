include_guard(GLOBAL)

# MinGW takes a manifest only as a resource; MSVC and clang-cl take the file as it is.
if(MINGW)
    enable_language(RC)
    file(WRITE "${CMAKE_BINARY_DIR}/utf8.rc" "1 24 \"${PROJECT_SOURCE_DIR}/cmake/utf8.manifest\"\n")
endif()

# Directory-wide on purpose: a fetched GoogleTest must be instrumented too.
if(ANPCX_ENABLE_SANITIZERS)
    add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address,undefined)
endif()

if(ANPCX_ENABLE_CLANG_TIDY)
    find_program(ANPCX_CLANG_TIDY clang-tidy HINTS /opt/homebrew/opt/llvm/bin REQUIRED)
endif()

if(ANPCX_ENABLE_COVERAGE)
    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        message(FATAL_ERROR "ANPCX_ENABLE_COVERAGE requires Clang/LLVM tools.")
    endif()
    add_compile_options(-fprofile-instr-generate -fcoverage-mapping)
    add_link_options(-fprofile-instr-generate)
endif()

# Call on every target this project owns. The flags never reach consumers.
function(anpcx_configure_target target_name)
    # MSVC takes none of the flags below. Not warnings-as-errors until the Windows port builds.
    if(MSVC)
        # clang-cl has the conforming preprocessor already, and /W4 turns on the warning disabled below.
        target_compile_options(${target_name} PRIVATE /W4 /permissive- /utf-8 /Zc:__cplusplus
            $<$<CXX_COMPILER_ID:MSVC>:/Zc:preprocessor>
            $<$<CXX_COMPILER_ID:Clang>:-Wno-missing-designated-field-initializers>)
        target_compile_definitions(${target_name} PRIVATE _CRT_SECURE_NO_WARNINGS)
        get_target_property(type ${target_name} TYPE)
        if(type STREQUAL "EXECUTABLE")
            # Paths and arguments are UTF-8 throughout, also through the narrow Win32 functions.
            target_sources(${target_name} PRIVATE ${PROJECT_SOURCE_DIR}/cmake/utf8.manifest)
        endif()
        return()
    endif()
    target_compile_options(${target_name} PRIVATE
        -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion
        -Wswitch-enum -Wnon-virtual-dtor -Wold-style-cast -Wimplicit-fallthrough
        # clang-tidy rejects the `{}` this warning asks for on class members.
        $<$<CXX_COMPILER_ID:Clang,AppleClang>:-Wno-missing-designated-field-initializers>
        $<$<CXX_COMPILER_ID:GNU>:-Wno-missing-field-initializers>
        $<$<BOOL:${ANPCX_WARNINGS_AS_ERRORS}>:-Werror>)
    get_target_property(type ${target_name} TYPE)
    if(MINGW AND type STREQUAL "EXECUTABLE")
        target_sources(${target_name} PRIVATE "${CMAKE_BINARY_DIR}/utf8.rc")
    endif()
    if(ANPCX_ENABLE_CLANG_TIDY)
        set_target_properties(${target_name} PROPERTIES CXX_CLANG_TIDY "${ANPCX_CLANG_TIDY}")
    endif()
endfunction()
