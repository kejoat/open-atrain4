# OpenA4: reimplementation of A IV Network$ (A-Train IV). Build: see docs/building.md.
cmake_minimum_required(VERSION 3.28)

# The one place of the version number (ADR 0013, 0018): --version, the title screen, logs, crash reports, saves and
# the release packages all take it from here.
project(OpenA4
    VERSION 1.0.0
    DESCRIPTION "Open-source reimplementation of A IV Network$ / A-Train IV"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)   # for clang-tidy and editors

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(OpenA4Options)

option(OPENA4_BUILD_TESTS "Build the test suites" ON)

add_subdirectory(src)
include(OpenA4Install)  # release layout for the installers (cmake --install)

if(OPENA4_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
    # #448: no test ever plays sound on the machine's speakers (the code already picks the dummy driver in headless
    # and scripted modes; this is the second safety net). Appended, so a test's own ENVIRONMENT stays.
    set(OA4_SILENT_TEST_ENV "SDL_AUDIO_DRIVER=set:dummy" "SDL_AUDIODRIVER=set:dummy" "OA4_MUTE=set:1"
                                "SDL_VIDEO_DRIVER=set:offscreen" "SDL_VIDEODRIVER=set:offscreen" "OA4_HIDE_WINDOWS=set:1")
    function(oa4_silence_tests dir)
        get_property(dir_tests DIRECTORY "${dir}" PROPERTY TESTS)
        if(dir_tests)
            set_property(TEST ${dir_tests} DIRECTORY "${dir}" APPEND PROPERTY ENVIRONMENT_MODIFICATION ${OA4_SILENT_TEST_ENV})
        endif()
        get_property(subdirs DIRECTORY "${dir}" PROPERTY SUBDIRECTORIES)
        foreach(sub IN LISTS subdirs)
            oa4_silence_tests("${sub}")
        endforeach()
    endfunction()
    oa4_silence_tests("${CMAKE_CURRENT_SOURCE_DIR}")
endif()
