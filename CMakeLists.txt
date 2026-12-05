# OpenA4: reimplementation of A IV Network$ (A-Train IV). Build: see docs/building.md.
cmake_minimum_required(VERSION 3.28)

# The one place of the version number (ADR 0013, 0018): --version, the title screen, logs, crash reports, saves and
# the release packages all take it from here.
project(OpenA4
    VERSION 0.1.0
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
endif()
