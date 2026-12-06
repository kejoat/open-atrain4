# world: the game's map model (cells, heights, sprite selection) loaded from a map/save folder. No SDL, no rendering.
# Depends on core and formats; tables that live in the original's EXE are read at run time (exe_tables.hpp).
openA4_add_module(world
    SOURCES
        src/exe_tables.cpp
        src/map_data.cpp
        src/memory_snapshot.cpp
        src/sprite_resolver.cpp
    DEPS oa4::core oa4::formats)
