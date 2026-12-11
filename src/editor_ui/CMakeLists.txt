# editor_ui: the map editor's shell (docs/design/map-editor.md 8; roadmap M9.3): Dear ImGui panels docked on the game's
# map view (ADR 0015), picking, overlays, shortcuts, file operations and the editor loop of `openA4 --editor`. The
# editable state and every rule stay in editor (no ImGui); the pure parts here (tools, shortcuts, view, overlay
# geometry, texts) are unit-tested without a window.
find_package(imgui CONFIG REQUIRED)

openA4_add_module(editor_ui
    SOURCES
        src/choices.cpp
        src/generate_dialog.cpp
        src/ghost.cpp
        src/panels/catalogue_panel.cpp
        src/picture_list.cpp
        src/plain.cpp
        src/preview.cpp
        src/run.cpp
        src/script.cpp
        src/shell.cpp
        src/texts.cpp
        src/tools.cpp
        src/ui_scale.cpp
        src/tools/terrain_tool.cpp
        src/tools/super_project_tool.cpp
        src/tools/scenario_tool.cpp
        src/tools/tower_tool.cpp
        src/tools/transport_tool.cpp
        src/tools/vehicle_tool.cpp
        src/view.cpp
    DEPS oa4::core oa4::content oa4::world oa4::render oa4::editor oa4::mapgen oa4::mods oa4::platform oa4::app_texts oa4::ui)
target_link_libraries(oa4_editor_ui PRIVATE imgui::imgui)
