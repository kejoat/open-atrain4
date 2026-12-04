# Project-wide compiler settings: warnings as errors, sanitizers, debug-mode bounds checks (ADR 0001).

option(OPENA4_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" ON)
set(OPENA4_SANITIZE "" CACHE STRING "Sanitizers to enable: empty, 'address', 'address,undefined'")

# Applied to every OpenA4 target via openA4_configure_target().
function(openA4_configure_target target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8 /Zc:__cplusplus /EHsc)
        if(OPENA4_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE /WX)
        endif()
    else()
        target_compile_options(${target} PRIVATE
            -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion -Wold-style-cast
            -Wnon-virtual-dtor -Woverloaded-virtual -Wnull-dereference -Wimplicit-fallthrough)
        if(OPENA4_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE -Werror)
        endif()
    endif()

    # Bounds-checked standard containers in debug builds.
    if(NOT MSVC)
        target_compile_definitions(${target} PRIVATE $<$<CONFIG:Debug>:_GLIBCXX_ASSERTIONS>)
    endif()

    if(OPENA4_SANITIZE)
        if(MSVC)
            # MSVC supports AddressSanitizer only.
            target_compile_options(${target} PRIVATE /fsanitize=address)
        else()
            target_compile_options(${target} PRIVATE -fsanitize=${OPENA4_SANITIZE} -fno-omit-frame-pointer
                                                     -fno-sanitize-recover=all)
            target_link_options(${target} PRIVATE -fsanitize=${OPENA4_SANITIZE})
        endif()
    endif()
endfunction()
