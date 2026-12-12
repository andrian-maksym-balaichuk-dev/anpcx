include_guard(GLOBAL)

# Directory-wide on purpose: a fetched GoogleTest must be instrumented too.
if(CX_ENABLE_SANITIZERS)
    add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address,undefined)
endif()

if(CX_ENABLE_CLANG_TIDY)
    find_program(CX_CLANG_TIDY clang-tidy HINTS /opt/homebrew/opt/llvm/bin REQUIRED)
endif()

# Call on every target this project owns. The flags never reach consumers.
function(cx_configure_target target_name)
    target_compile_options(${target_name} PRIVATE
        -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion
        -Wswitch-enum -Wnon-virtual-dtor -Wold-style-cast -Wimplicit-fallthrough
        # clang-tidy rejects the `{}` this warning asks for on class members.
        $<$<CXX_COMPILER_ID:Clang,AppleClang>:-Wno-missing-designated-field-initializers>
        $<$<BOOL:${CX_WARNINGS_AS_ERRORS}>:-Werror>)
    if(CX_ENABLE_CLANG_TIDY)
        set_target_properties(${target_name} PROPERTIES CXX_CLANG_TIDY "${CX_CLANG_TIDY}")
    endif()
endfunction()
