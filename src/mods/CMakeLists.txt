# mods: mod.json manifest, package reader (folders and zips), catalog of the mods folder, resolver (design
# docs/design/mod-api.md section 8), VFS layers, mod texts and mod maps (section 7), the client of the signed mod
# index (docs/design/mod-index.md). No SDL, no Lua. libzip (BSD-3-Clause, D10), libcurl (HTTPS: schannel on Windows,
# OpenSSL elsewhere) and libsodium (Ed25519/BLAKE2b; both D12) stay private.
find_package(libzip CONFIG REQUIRED)
find_package(CURL REQUIRED)
find_package(unofficial-sodium CONFIG REQUIRED)
openA4_add_module(mods
    SOURCES
        src/json_value.cpp
        src/semver.cpp
        src/manifest.cpp
        src/zip_reader.cpp
        src/zip_writer.cpp
        src/package.cpp
        src/resolver.cpp
        src/rule_patch.cpp
        src/vfs_layer.cpp
        src/mod_texts.cpp
        src/mod_maps.cpp
        src/mod_setup.cpp
        src/art_check.cpp
        src/mod_index.cpp
        src/minisign.cpp
        src/index_client.cpp
        src/sodium_backend.cpp
        src/https_fetcher.cpp
    DEPS oa4::core oa4::formats oa4::content oa4::sim)
target_link_libraries(oa4_mods PRIVATE libzip::zip CURL::libcurl unofficial-sodium::sodium)
# vcpkg builds libsodium as a static library on every triplet used here; its headers need to know (no dllimport).
target_compile_definitions(oa4_mods PRIVATE SODIUM_STATIC=1)
