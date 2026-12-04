# core: basic building blocks shared by every module (no SDL, no file-system policy, no game rules).
configure_file(src/version.cpp.in ${CMAKE_CURRENT_BINARY_DIR}/version.cpp @ONLY)
openA4_add_module(core SOURCES ${CMAKE_CURRENT_BINARY_DIR}/version.cpp)
