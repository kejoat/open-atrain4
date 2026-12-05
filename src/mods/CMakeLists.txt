# mods: mod.json manifest parser and validator (design docs/design/mod-api.md section 8). No SDL, no Lua.
openA4_add_module(mods
    SOURCES
        src/json_value.cpp
        src/semver.cpp
        src/manifest.cpp
    DEPS oa4::core oa4::content)
