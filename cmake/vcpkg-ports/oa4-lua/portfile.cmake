# Lua 5.4 for the OpenA4 mod sandbox: compiled as C++ (Lua errors are C++ exceptions, so they unwind destructors),
# deterministic hash seed, sort pivot and power, strict floating point. The overrides come in through LUA_USER_H
# (oa4_lua_user.h) and one extra source file (oa4_lua_det.c); the only changes to Lua's own sources are two small
# patches: the pattern matcher reports its steps (lstrlib-match-steps.patch) and string comparisons the bytes they
# compare (lvm-compare-bytes.patch), so the mod sandbox can charge backtracking, long scans and compares to the
# instruction budget (security review M8.13 and its re-review; the count hook does not see work inside C functions).
vcpkg_check_linkage(ONLY_STATIC_LIBRARY)

vcpkg_download_distfile(ARCHIVE
    URLS "https://www.lua.org/ftp/lua-${VERSION}.tar.gz"
    FILENAME "lua-${VERSION}.tar.gz"
    SHA512 875ad1f6df3ba63722b5069564c9d3a4057b4c3564c691061bb49cf6cdf5d2e303f05762bd46797b444aaf992c03021f423df142123eebf86751fd77edaf8060
)
vcpkg_extract_source_archive(SOURCE_PATH ARCHIVE "${ARCHIVE}" PATCHES lstrlib-match-steps.patch lvm-compare-bytes.patch)

file(COPY
    "${CMAKE_CURRENT_LIST_DIR}/CMakeLists.txt"
    "${CMAKE_CURRENT_LIST_DIR}/oa4_lua_user.h"
    "${CMAKE_CURRENT_LIST_DIR}/oa4_lua.h"
    "${CMAKE_CURRENT_LIST_DIR}/oa4_lua_det.c"
    DESTINATION "${SOURCE_PATH}")

vcpkg_cmake_configure(SOURCE_PATH "${SOURCE_PATH}")
vcpkg_cmake_install()
vcpkg_copy_pdbs()
vcpkg_cmake_config_fixup(PACKAGE_NAME oa4-lua CONFIG_PATH share/oa4-lua)
file(REMOVE_RECURSE "${CURRENT_PACKAGES_DIR}/debug/include")

# The licence is the last section of doc/readme.html.
file(READ "${SOURCE_PATH}/doc/readme.html" readme)
string(REGEX REPLACE "^.*<H2><A NAME=\"license\">License</A></H2>" "" license "${readme}")
string(REGEX REPLACE [[<A HREF="([^"]+)">([^<]*)</A>]] "\\2 [\\1]" license "${license}")
string(REGEX REPLACE "<[^>]*>" "" license "${license}")
string(REGEX REPLACE "\n\n+" "\n\n" license "${license}")
file(WRITE "${CURRENT_PACKAGES_DIR}/share/${PORT}/copyright" "${license}")
file(INSTALL "${CMAKE_CURRENT_LIST_DIR}/usage" DESTINATION "${CURRENT_PACKAGES_DIR}/share/${PORT}")
