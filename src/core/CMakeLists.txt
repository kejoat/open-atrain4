# core: basic building blocks shared by every module (no SDL, no file-system policy, no game rules); SHA-256.
configure_file(src/version.cpp.in ${CMAKE_CURRENT_BINARY_DIR}/version.cpp @ONLY)

find_package(spdlog CONFIG REQUIRED)
find_package(cpptrace CONFIG REQUIRED)

openA4_add_module(core SOURCES
    ${CMAKE_CURRENT_BINARY_DIR}/version.cpp
    src/log.cpp
    src/scopes.cpp
    src/crash.cpp
    src/sha256.cpp)

# spdlog and cpptrace stay private: other modules log through oa4/core/log.hpp only (ADR 0003).
target_link_libraries(oa4_core PRIVATE spdlog::spdlog cpptrace::cpptrace)
if(WIN32)
    target_link_libraries(oa4_core PRIVATE dbghelp)   # MiniDumpWriteDump
endif()
# Log lines show source paths relative to the repository root.
target_compile_definitions(oa4_core PRIVATE OA4_SOURCE_ROOT="${PROJECT_SOURCE_DIR}/")
