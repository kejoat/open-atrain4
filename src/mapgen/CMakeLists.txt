# mapgen: the random map generator (docs/design/random-map-generator.md, issue #265). A pure library on top of the
# editor core: it builds a Document through commands, validates it and leaves the saving to the caller. No SDL, no
# ImGui, no sim internals beyond what the editor exposes.
openA4_add_module(mapgen
    SOURCES
        src/generator.cpp
        src/heightfield.cpp
        src/network.cpp
        src/params.cpp
        src/preview.cpp
        src/random.cpp
        src/scenario.cpp
        src/towns.cpp
        src/vegetation.cpp
    DEPS oa4::core oa4::formats oa4::save oa4::editor)
