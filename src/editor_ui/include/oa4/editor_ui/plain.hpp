#pragma once
// Plain-language texts of the player-facing editor (#71 items 2, 8, 16): the names of the ground types and town
// houses, refusals of every tool as one sentence for the pointer and the status line (the technical message, the rule
// and the values follow only in expert mode), and the Select tool's "what is here?" in words. Pure: no ImGui, so the
// texts are unit-tested.
#include <string>
#include <string_view>

#include "oa4/editor/document.hpp"
#include "oa4/editor/ground.hpp"
#include "oa4/editor_ui/texts.hpp"

namespace oa4::editor_ui {

// "Freies Land" / "Open land", "Feld", "Wald", "Gekauftes Land", "Kleine Häuser", "Wohnblöcke".
[[nodiscard]] std::string surface_label(editor::Surface s, Lang lang);
// One-line explanation for the tooltip of a ground or town tile.
[[nodiscard]] std::string surface_hint(editor::Surface s, Lang lang);
// "Junger Wald" .. "Hoher Wald" (growth stages 0..3).
[[nodiscard]] std::string forest_stage_label(int stage, Lang lang);
// What a cell holds in one or two words ("Hang", "Wasser", "Hochhaus").
[[nodiscard]] std::string cell_kind_label(editor::CellKind k, Lang lang);

// Why a ground type or town house cannot be painted here ("Nur auf ebenem Land.").
[[nodiscard]] std::string surface_refusal_text(editor::SurfaceRefusal r, const editor::CellInfo& cell, Lang lang);
// A refused editor command of any tool as one sentence (terrain, ground, buildings, town, tracks, stations, vehicles,
// Super Projects). Unknown cases get a sentence for their refusal kind, never the raw message.
[[nodiscard]] std::string plain_refusal(const editor::Result& r, Lang lang);
// `plain`, and in expert mode the technical message behind it ("Platz belegt. [set_tower (3, 4): ...]").
[[nodiscard]] std::string with_detail(std::string plain, std::string_view technical, bool expert);

// The Select tool in simple mode: "Feld, Ebene 3, eben. Gehört: niemandem. Gleis: keins." (#71 item 16).
[[nodiscard]] std::string describe_cell_text(const editor::CellInfo& cell, bool owned_by_player, Lang lang);

}  // namespace oa4::editor_ui
