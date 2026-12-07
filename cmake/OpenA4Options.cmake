# Project-wide compiler settings: warnings as errors, sanitizers, debug-mode bounds checks (ADR 0001).

option(OPENA4_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" ON)
set(OPENA4_SANITIZE "" CACHE STRING "Sanitizers to enable: empty, 'address', 'address,undefined'")

# The code uses no C++20 modules: skip CMake's per-source dependency scan (on by default for C++20 with Ninja), which
# runs the preprocessor a second time for every file and is not cacheable by ccache/sccache.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

# With a compiler cache (CMAKE_CXX_COMPILER_LAUNCHER: ccache locally via build.ps1/build.sh, sccache in CI) or env
# OPENA4_EMBED_DEBUG_INFO=1: embed debug info in the objects (/Z7) instead of a shared PDB (/Zi), which the caches
# cannot handle. Builds without a launcher keep /Zi.
if(MSVC AND ("$ENV{OPENA4_EMBED_DEBUG_INFO}" OR CMAKE_CXX_COMPILER_LAUNCHER))
    # Read when a target is created (CMP0141), so this must come before add_subdirectory().
    set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "$<$<CONFIG:Debug,RelWithDebInfo>:Embedded>")
endif()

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
            # GCC 13's -Wnull-dereference and -Warray-bounds give false positives inside libstdc++ (<streambuf>,
            # memmove in stl_algobase.h) once the optimiser inlines it (release builds); keep them as warnings
            # there instead of failing the build. Debug builds still treat them as errors.
            if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
                target_compile_options(${target} PRIVATE
                    $<$<NOT:$<CONFIG:Debug>>:-Wno-error=null-dereference>
                    $<$<NOT:$<CONFIG:Debug>>:-Wno-error=array-bounds>)
            endif()
        endif()
    endif()

    # 8 MiB main-thread stack on Windows too (its default is 1 MiB; Linux and macOS have 8 MiB): mod scripts run on the
    # game thread, and Lua allows 200 nested C calls (pcall, metamethods, gsub callbacks), which in debug and ASan
    # builds needs more than 1 MiB. Without it, `local function f() return select(2, pcall(f)) end f()` overflowed
    # the stack instead of ending in Lua's "C stack overflow" error (security review M8.13).
    get_target_property(oa4_target_type ${target} TYPE)
    if(MSVC AND oa4_target_type STREQUAL "EXECUTABLE")
        target_link_options(${target} PRIVATE /STACK:8388608)
    endif()

    # Bounds-checked standard containers in debug builds.
    if(NOT MSVC)
        target_compile_definitions(${target} PRIVATE $<$<CONFIG:Debug>:_GLIBCXX_ASSERTIONS>)
    endif()

    if(OPENA4_SANITIZE)
        if(MSVC)
            # MSVC supports AddressSanitizer only. Its container annotations must match all linked libraries;
            # vcpkg builds the dependencies without ASan, so the annotations are switched off everywhere.
            target_compile_options(${target} PRIVATE /fsanitize=address)
            target_compile_definitions(${target} PRIVATE
                _DISABLE_STRING_ANNOTATION _DISABLE_VECTOR_ANNOTATION _DISABLE_OPTIONAL_ANNOTATION)
        else()
            target_compile_options(${target} PRIVATE -fsanitize=${OPENA4_SANITIZE} -fno-omit-frame-pointer
                                                     -fno-sanitize-recover=all)
            target_link_options(${target} PRIVATE -fsanitize=${OPENA4_SANITIZE})
        endif()
    endif()
endfunction()

# Declares a module library oa4_<name> (alias oa4::<name>) with include/ as public include dir and registers it for
# the test executable. Usage: openA4_add_module(core SOURCES src/a.cpp ... [DEPS oa4::other ...])
function(openA4_add_module name)
    cmake_parse_arguments(ARG "" "" "SOURCES;DEPS" ${ARGN})
    add_library(oa4_${name} STATIC ${ARG_SOURCES})
    add_library(oa4::${name} ALIAS oa4_${name})
    target_include_directories(oa4_${name} PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
    if(ARG_DEPS)
        target_link_libraries(oa4_${name} PUBLIC ${ARG_DEPS})
    endif()
    openA4_configure_target(oa4_${name})
    set_property(GLOBAL APPEND PROPERTY OA4_MODULE_TARGETS oa4_${name})
endfunction()

# Windows: the app icon (assets/icon/openA4.ico, issue #153) as the program's first icon group, so Explorer, shortcuts
# without their own icon and the taskbar show it; SDL's window class loads the same first icon. Other platforms get
# the icon from the desktop entry (Linux) or at run time (oa4::app::app_icon()).
function(openA4_add_program_icon target)
    if(NOT WIN32)
        return()
    endif()
    set(rc "${PROJECT_BINARY_DIR}/openA4-icon.rc")
    set(OA4_ICON_FILE "${PROJECT_SOURCE_DIR}/assets/icon/openA4.ico")
    file(CONFIGURE OUTPUT "${rc}" @ONLY CONTENT [[
// Generated by openA4_add_program_icon (cmake/OpenA4Options.cmake); do not edit.
1 ICON "@OA4_ICON_FILE@"
]])
    target_sources(${target} PRIVATE "${rc}")
    set_property(SOURCE "${rc}" APPEND PROPERTY OBJECT_DEPENDS "${OA4_ICON_FILE}")
endfunction()
