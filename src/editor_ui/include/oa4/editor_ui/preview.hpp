#pragma once
// Built-in preview graphics for the editor without game data (headless smoke tests, CI): made-up terrain masks,
// view tables and a palette, no sprites. Never game data: the shapes and colours are invented here, so the terrain
// shows as plain diamonds and buildings, tracks and vehicles are not drawn.
#include "oa4/formats/palette.hpp"
#include "oa4/render/map_view.hpp"
#include "oa4/world/game_tables.hpp"

namespace oa4::editor_ui {

struct PreviewSet {
    render::MapGraphics graphics{};
    world::GameTables tables{};
    formats::Palette palette{};
};

[[nodiscard]] PreviewSet make_preview_set();

}  // namespace oa4::editor_ui
