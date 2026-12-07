#pragma once
// The map editor's own texts in German and English (ADR 0012). UTF-8 for the ImGui panels (the default ImGui font
// covers Latin-1, so umlauts work); never game data.
#include <cstdint>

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
    count_,
};

// The text in UTF-8; never null.
[[nodiscard]] const char* tr(Str id, Lang lang) noexcept;

}  // namespace oa4::editor_ui
