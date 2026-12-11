#pragma once
// The map editor's own texts in German and English (ADR 0012). UTF-8 for the ImGui panels (the default ImGui font
// covers Latin-1, so umlauts work); never game data.
#include <cstdint>
#include <string>
#include <string_view>

namespace oa4::editor_ui {

enum class Lang : std::uint8_t { de, en };

// One German/English pair (UTF-8) of a tool panel (tool_texts.hpp).
struct UiText {
    const char* de;
    const char* en;
};

[[nodiscard]] constexpr const char* pick_text(const UiText& t, Lang lang) noexcept {
    return lang == Lang::de ? t.de : t.en;
}

enum class Str : std::uint16_t {
    app_title,
    menu_file,
    menu_edit,
    menu_view,
    file_new_blank,
    file_new_cleared,
    file_open,
    file_save,
    file_save_as,
    file_quit,
    edit_undo,
    edit_redo,
    view_half_size,
    view_rotated,
    view_mesh,
    view_cut_level,
    view_overlays,
    view_grid,
    view_cursor,
    view_brush,
    view_markers,
    view_reset_layout,
    language,
    view_ui_scale,
    view_ui_scale_auto,
    panel_tools,
    panel_inspector,
    panel_catalogue,
    panel_validation,
    panel_history,
    tool_select,
    tool_height,
    tool_ground,
    tool_building,
    tool_tower,
    tool_rail,
    tool_road,
    tool_station,
    tool_demolish,
    tool_vehicle,
    tool_super_project,
    tool_scenario,
    tool_later,
    tool_height_hint,
    working_level,
    level_surface,
    brush_size,
    no_cell,
    cell,
    cell_type,
    track_entry,
    height,
    corners,
    building_state,
    landclass,
    stack_db,
    stack_dr,
    catalogue_db,
    catalogue_dr,
    catalogue_rows,
    validation_pending,
    validation_none,
    validation_error,
    validation_warning,
    validation_info,
    history_start,
    history_dropped,
    read_only,
    read_only_hint,
    local_only,
    unsaved,
    discard_changes,
    discard_message,
    discard_button,
    exit_title,
    exit_save_question,
    exit_dont_save,
    exit_main_menu,
    open_title,
    open_folder,
    open_known,
    save_as_title,
    save_as_name,
    save_as_target,
    ok,
    cancel,
    status_opened,
    status_open_failed,
    status_saved,
    status_save_failed,
    status_refused,
    status_read_only_target,
    status_target_exists,
    status_no_change,
    preview_graphics,
    menu_export,
    export_map,
    export_save,
    export_package,
    export_dosbox,
    export_target,
    export_overwrite,
    export_drive_c,
    export_slot,
    export_author,
    export_license,
    export_mod_id,
    export_zip,
    status_exported,
    status_export_refused,
    validation_blocking,
    export_local_only,
    export_save_hint,
    dosbox_slots,  // heading of the slot list
    dosbox_slot_free,
    dosbox_slot_own,
    dosbox_slot_original,
    dosbox_backup,        // check box: back up the replaced folder first
    dosbox_replace,       // button when the chosen slot holds an own map
    dosbox_replace_hint,  // "this replaces ..."
    dosbox_original_hint,
    dosbox_with_save,  // check box: also write the scenario as save SAVnn
    dosbox_save_slot,
    dosbox_profile,
    view_expert,   // #71: Ansicht > Expertenmodus
    expert_badge,  // the status mark while expert mode is on
    panel_info,    // the Inspector panel in simple mode ("what is here?")
    hint_no_ground,
    ground_taken,
    hint_no_super_line,
    hint_terrain_blocked,
    hint_line_blocked,
    unlimited_on,
    unlimited_off,
    cells_found,
    validation_fix_next,
    validation_fix_next_tip,
    validation_stale,
    validation_group_tip,
    tip_undo,
    tip_redo,
    tip_undo_none,
    tip_redo_none,
    history_count,
    validation_no_cell,
    menu_help,
    help_keys_item,
    help_title,
    help_intro,
    help_rebind,
    help_legacy_title,
    help_legacy_right,
    help_legacy_pages,
    help_legacy_wheel,
    help_diff_title,
    help_diff_secondary,
    help_diff_over,
    help_diff_wheel,
    tip_key,
    tip_tool_select,
    tip_tool_height,
    tip_tool_ground,
    tip_tool_building,
    tip_tool_tower,
    tip_tool_rail,
    tip_tool_road,
    tip_tool_station,
    tip_tool_demolish,
    tip_tool_vehicle,
    tip_tool_super_project,
    tip_tool_scenario,
    count_,
};

// The text in UTF-8; never null.
[[nodiscard]] const char* tr(Str id, Lang lang) noexcept;

// #307: the player-facing name of an imported edition for the map lists ("Deutsche CD", "Diskette (EN)"); an unknown id
// comes back as it is, an empty one as an empty string.
[[nodiscard]] std::string edition_label(std::string_view edition_id, Lang lang);

}  // namespace oa4::editor_ui
