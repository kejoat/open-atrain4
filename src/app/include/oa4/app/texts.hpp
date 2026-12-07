#pragma once
// The remake's own menu texts in German and English (ADR 0012). The original game texts (A4.FMT, DIAL, PNAME) always
// come from the player's edition; these are only the windows and notes the remake adds. Texts are returned in the
// game's encoding (upper case, umlauts as the font's glyph letters f/g/h, see docs/spec/formats/texts.md).
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace oa4::app {

enum class Language : std::uint8_t { de, en };

[[nodiscard]] std::string_view language_code(Language language) noexcept;  // "de", "en"
[[nodiscard]] std::optional<Language> parse_language(std::string_view code) noexcept;

enum class Text : std::uint8_t {
    options,
    speed,
    pause,
    pause_hint,
    info,
    not_implemented,
    ok,
    close,
    on,
    off,
    messages,
    clock,
    clock_24,
    clock_12,
    day_night,
    language,
    language_name,  // the name of the language itself
    classic_canvas,
    smooth_scrolling,
    edge_scrolling,
    mouse_wheel,
    wheel_zoom,
    wheel_scroll,
    drag_scrolling,
    mux_videos,  // remake extra: the CD's MUX videos (intro, city entry, other NETMUX clips) on / off
    music_volume,
    effects_volume,
    slow,
    fast,
    sales,
    report,
    subsidiaries,
    growth,
    stocks,
    bank,
    trains_buses,
    build,
    project,
    rate,
    credit_limit,
    amount,
    term,
    year_one,
    years,
    interest,
    loans,
    due,
    balance_sheet,
    cash,
    land,
    buildings,
    vehicles,
    shares,
    total_assets,
    income_tax,
    wealth_tax,
    liabilities,
    share_capital,
    retained_profit,
    equity,
    revenue_ytd,
    expenses_ytd,
    profit_ytd,
    tax_due,
    bank_closed,
    no_loan_slot,
    game_won,
    game_lost,           // a reason the remake does not know (a mod's game.end_check)
    game_lost_bankrupt,  // check_game_end: cash <= 0
    game_lost_year,      // check_game_end: year 999 rolled over
    game_lost_takeover,  // news 0x17: %1 = the outside holder's A-IV shares, %2 = all A-IV shares (as shown, x 10)
    load_failed,
    save_failed,
    slot_empty,
    classic_save_refused,
    bug_fixes,
    gameplay_tweaks,
    fixes_profile_all,
    fixes_profile_none,
    fixes_profile_custom,
    rules_hint_new,
    rules_hint_running,
    all_off,
    modified_rules,
    original_rules,
    info_map,
    info_date,
    info_rules,
    map_editor,
    classic_restart,  // title menu (remake only): start again in Classic mode
    rules_hint_keys,
    mods,
    mods_later,
    mods_changed,
    main_menu,
    main_menu_unsaved,
    mod_suspended,       // %1 = mod, %2 = cause
    mod_cause_errors,    // %1 = count, %2 = hook
    mod_cause_budget,    // %1 = hook
    mod_cause_memory,    // %1 = hook
    mod_cannot_start,    // %1 = mod, %2 = reason
    mod_not_loaded,      // %1 = mod, %2 = reason
    ghost_preview,       // P2: Optionen caption
    ghost_refused,       // P2: reason box when the refusal has no message of the original
    one_click_messages,  // Optionen caption: a message box closes on the first click
    right_click_menu,    // Optionen caption: a right click closes the open left sub-menu
    news_animations,     // Optionen caption: the news show their RE_<n>.FLC animation (off = the original's /NV)
    demolish,            // the remake's demolish tool (#81): tool window title
    demolish_row,        // ... its BAUEN row, mixed case like the original's row labels (#140; ui::draw_menu_label)
    monorail_start,      // Modern (#134): where a monorail line may start (the original only says "not possible")
    better_menus,        // Optionen caption (#114): tool windows beside the menu, menu clickable meanwhile
    rule_clamped,        // rule pages (#104): %1, %2 = the range a typed value was kept within
    all_on,              // rule pages (#103): ALLES EIN
    rule_new_game_only,  // rule pages (#103): the badge of a rule that acts only when a new game starts
    rules_legend_usage,  // rule pages (#103): how the legend works
    rules_badge_note,    // rule pages (#103): what the badge means
    rule_locked,         // rule pages (#148): a running game's rule that changes only for a new game, then the reason:
    rule_lock_new_game,  //   sim::MidGame::new_game_only
    rule_lock_random,    //   random_source
    rule_lock_saved,     //   saved_data
    rule_lock_project,   //   planned_project
    rule_lock_prices,    //   price_base
    picture_format,      // Optionen caption (#125): file format of the BMP button
    better_pictures,     // Optionen caption (#125): the BMP button writes the whole map in true colour
    picture_saved,       // #125: %1 = the file's path
    picture_failed,      // #125: %1 = the file's path
    count_,
};

// The text in the game's encoding.
[[nodiscard]] std::string text(Text id, Language language);
// The text as written in the table (UTF-8), for the remake's own lettering (ui::draw_menu_label).
[[nodiscard]] std::string_view text_utf8(Text id, Language language);

// UTF-8 to the game's encoding: ASCII letters upper case, Ae/Oe/Ue (either case) -> 'f'/'g'/'h', sharp s -> "SS";
// other non-ASCII characters become '?'.
[[nodiscard]] std::string to_game_text(std::string_view utf8);

// Game text for the 8-pixel fonts (ASC08L/S): only the sharp s ('i', no glyph there) becomes "SS". Ae/Oe/Ue
// ('f'/'g'/'h') stay: ui::draw_text8 composes them from A/O/U plus two dots (#146). Use it for every text drawn with
// draw_text8 / FMT record types 5, 6, 7.
[[nodiscard]] std::string to_small_text(std::string_view game_text);

// Whole DM with thousands separators ("1.234.567 DM" / "1,234,567 DM").
[[nodiscard]] std::string format_dm(std::int64_t dm, Language language);

// A count with thousands separators ("185.000" / "185,000").
[[nodiscard]] std::string format_count(std::int64_t n, Language language);

// "%1".."%9" in `text` replaced by `args` (missing ones by nothing). One pass, so a value that contains "%1" (a
// mod's error message) is never expanded again.
[[nodiscard]] std::string fill_text(std::string_view text, const std::vector<std::string>& args);

}  // namespace oa4::app
