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
    build_over,
    sp_build_over,  // remake extra: Super Projects buy out the buildings on their line (super-projects.md 12)
    auto_connect,   // remake extra P3: slopes open a blocking road / track end (transport.md 3.8.3a)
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
    fix_all,
    fixes_none,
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
    project_map,         // SP.4: Optionen caption (super-project pick on the main map)
    title_edge_fill,     // Optionen caption: the title picture's edges fill the bars (render/edge_fill.hpp)
    one_click_messages,  // Optionen caption: a message box closes on the first click
    full_system_button,  // Optionen caption: System button, left panels and icons react up to the screen edge
    right_click_menu,    // Optionen caption: a right click closes the open left sub-menu
    boerse_refresh,      // Optionen caption: the Börse redraws its counts after a trade
    news_animations,     // Optionen caption: the news show their RE_<n>.FLC animation (off = the original's /NV)
    demolish,            // the remake's demolish tool (#81): tool window title
    demolish_row,        // ... its BAUEN row, mixed case like the original's row labels (#140; ui::draw_menu_label)
    monorail_start,      // Modern (#134): where a monorail line may start (the original only says "not possible")
    better_menus,        // Optionen caption (#114): tool windows beside the menu, menu clickable meanwhile
    rule_clamped,        // rule pages (#104): %1, %2 = the range a typed value was kept within
    count_,
};

// The text in the game's encoding.
[[nodiscard]] std::string text(Text id, Language language);
// The text as written in the table (UTF-8), for the remake's own lettering (ui::draw_menu_label).
[[nodiscard]] std::string_view text_utf8(Text id, Language language);

// UTF-8 to the game's encoding: ASCII letters upper case, Ae/Oe/Ue (either case) -> 'f'/'g'/'h', sharp s -> "SS";
// other non-ASCII characters become '?'.
[[nodiscard]] std::string to_game_text(std::string_view utf8);

// Game text for the 8-pixel fonts (ASC08L/S), which only reach code 0x63 and so have no Ae/Oe/Ue glyphs ('f'/'g'/'h'
// are drawn blank there): they become "AE"/"OE"/"UE", the original's spelling where it has no umlaut glyph. Use it for
// every text drawn with draw_text8 / FMT record types 5, 6, 7.
[[nodiscard]] std::string to_small_text(std::string_view game_text);

// Whole DM with thousands separators ("1.234.567 DM" / "1,234,567 DM").
[[nodiscard]] std::string format_dm(std::int64_t dm, Language language);

// A count with thousands separators ("185.000" / "185,000").
[[nodiscard]] std::string format_count(std::int64_t n, Language language);

// "%1".."%9" in `text` replaced by `args` (missing ones by nothing). One pass, so a value that contains "%1" (a
// mod's error message) is never expanded again.
[[nodiscard]] std::string fill_text(std::string_view text, const std::vector<std::string>& args);

}  // namespace oa4::app
