# editor: the map editor's core (docs/design/map-editor.md 3, 6; roadmap M9.2): the editable Document, commands with
# transactions, undo/redo by byte-diff mementos, the command journal and autosave. No SDL, no ImGui: the panels live in
# app, the CLI uses the same library. Links sim/save/world/mods (package export), never render/ui/platform.
openA4_add_module(editor
    SOURCES
        src/autosave.cpp
        src/catalogue.cpp
        src/commands.cpp
        src/document.cpp
        src/export.cpp
        src/ground.cpp
        src/history.cpp
        src/journal.cpp
        src/scenario.cpp
        src/template.cpp
        src/tower.cpp
        src/terrain.cpp
        src/transport.cpp
        src/validator.cpp
        src/super_project.cpp
        src/vehicle.cpp
    DEPS oa4::core oa4::formats oa4::world oa4::sim oa4::save oa4::mods)
