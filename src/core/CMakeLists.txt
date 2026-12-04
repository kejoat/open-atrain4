# core: basic building blocks shared by every module (no SDL, no file-system policy, no game rules).
configure_file(src/version.cpp.in ${CMAKE_CURRENT_BINARY_DIR}/version.cpp @ONLY)

add_library(oa4_core STATIC ${CMAKE_CURRENT_BINARY_DIR}/version.cpp)
add_library(oa4::core ALIAS oa4_core)
target_include_directories(oa4_core PUBLIC include)
openA4_configure_target(oa4_core)
