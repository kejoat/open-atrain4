# save: reads and writes the original's map/save folders (AV.DAT codec, 16-file set, new game from a map) and the remake's
# OPENA4.JSON sidecar (ADR 0006). No SDL, no rendering; depends on core, formats (error type) and sim (game state).
openA4_add_module(save
    SOURCES
        src/av_codec.cpp
        src/catalogue_ext.cpp
        src/command_json.cpp
        src/json.cpp
        src/new_game.cpp
        src/save_set.cpp
        src/sidecar.cpp
    DEPS oa4::core oa4::formats oa4::sim)
