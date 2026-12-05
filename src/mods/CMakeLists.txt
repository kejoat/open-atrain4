# mods: mod.json manifest, package reader (folders and zips), catalog of the mods folder, resolver (design
# docs/design/mod-api.md section 8), VFS layers, mod texts and mod maps (section 7), the client of the signed mod
# index (docs/design/mod-index.md; file:// only until D12). No SDL, no Lua. libzip (BSD-3-Clause, D10) stays private.
find_package(libzip CONFIG REQUIRED)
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
    DEPS oa4::core oa4::formats oa4::content oa4::sim)
target_link_libraries(oa4_mods PRIVATE libzip::zip)
