# mods: mod.json manifest, package reader (folders and zips), catalog of the mods folder and resolver (design
# docs/design/mod-api.md section 8). No SDL, no Lua. libzip (BSD-3-Clause, D10) stays private.
find_package(libzip CONFIG REQUIRED)
openA4_add_module(mods
    SOURCES
        src/json_value.cpp
        src/semver.cpp
        src/manifest.cpp
        src/zip_reader.cpp
        src/package.cpp
        src/resolver.cpp
        src/rule_patch.cpp
    DEPS oa4::core oa4::content oa4::sim)
target_link_libraries(oa4_mods PRIVATE libzip::zip)
