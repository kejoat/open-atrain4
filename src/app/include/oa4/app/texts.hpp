#pragma once
// The remake's own menu texts in German and English (ADR 0012). The original game texts (A4.FMT, DIAL, PNAME) come
// from the player's editions (original_texts.hpp); these are only the windows and notes the remake adds. Texts are
// returned in the game's encoding (upper case, umlauts as the font's glyph letters f/g/h, docs/spec/formats/texts.md).
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace oa4::mods {
class ModTexts;
}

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
    rule_locked,         // rule pages (#148): a running game's rule that cannot change now, then the reason:
    rule_lock_new_game,  //   sim::cmd::RuleLock::new_game_only
    rule_lock_random,    //   random_source
    rule_lock_saved,     //   catalogue_extended
    rule_lock_project,   //   project_planned
    rule_lock_prices,    //   price_base
    picture_format,      // Optionen caption (#181): the row of the BMP button's four modes (BMP (CLASSIC) / BMP / PNG /
                         // JPG)
    picture_saved,       // #125, #184: %1 = the file's name, %2 = its folder's name (never a path)
    picture_failed,      // #125, #184: %1 = the short reason
    portal_question,     // Modern (#133): the question after track laid to the map edge
    portal_cost,         // ... its second line, %1 = the fee
    answer_yes,          // buttons of the remake's question window
    answer_no,
    rule_lock_money,    // rule pages (#148): RuleLock::money_over_cap
    rule_lock_classic,  // rule pages (#148): a Classic game keeps its rules (set_rule: Reason::rules_classic)
    texts_missing,      // #169: menus switched to a language without imported game data
    mouse_confine,      // Optionen caption (#178): the mouse pointer stays inside the game window
    graphics,           // Optionen (#180): caption of the fullscreen / window pair, first of the graphics rows
    fullscreen,         // ... its buttons
    windowed,
    display_format,      // Optionen (#180): FORMAT drop-down (canvas shape)
    resolution,          // Optionen (#180): AUFLÖSUNG drop-down (window size / display mode)
    keep_display,        // Optionen (#180): the confirmation after a graphics change, %1 = seconds left
    train_outside,       // Modern (#192): note in the train schedule while the train waits outside the map
    bus_outside,         // ... the same in the bus schedule
    bridge_start,        // Modern (#194): where a bridge starts (the original says "must be elevated and over water")
    monorail_start_any,  // Modern with tweak.monorail_any_platform (#199): where a monorail line may start then
    rule_lock_free_placed,  // rule pages (#195): RuleLock::free_placed
    autosave,               // Optionen caption (#260) and its three values
    autosave_off,
    autosave_monthly,
    autosave_quarterly,
    quick_load_question,  // #260: the question before F9 replaces an unsaved game (two lines)
    quick_load_unsaved,
    no_quicksave,  // #260: F9 without a quick save
    slot_quick,    // #263: the load list's names of the QUICK slot and the autosave slots (autosave: + number)
    slot_autosave,
    vehicle_list,    // System menu (#264, Modern): the vehicle list
    station_list,    // System menu (#264, Modern): the station list
    history_graph,   // System menu (#264, Modern): the history graphs
    auto_pause,      // Optionen caption (#267): after a message the game stays paused until a click
    colour_blind,    // Optionen caption (#267): colour-blind-friendly colours for the remake's overlays
    language_pack,   // Optionen caption (#269): a translation file of the remake's own texts
    larger_text,     // Optionen caption (#286): dialogs that fit are shown twice as big
    replay_view,     // title System menu (#266, Modern): the list of recorded games to watch (also its caption)
    replay_none,     // #266: the list's note when no replay exists
    replay_hud,      // #266: the overlay's title
    replay_desync,   // #266: the playback stopped, the recorded game and this run differ
    replay_end,      // #266: the recording is over
    replay_keys,     // #266: the keys of the viewer (one line)
    record_replays,  // Optionen (#288): the caption of the replay recording switch (values: on / off)
    music_source,    // Optionen (#289): the caption of the music source button and its four values
    music_auto,
    music_cd,
    music_adlib,
    music_mod,
    quick_saved_note,  // #331: the short grey note after F5 / F9 and its failure
    quick_loaded_note,
    no_quicksave_note,
    rule_lock_over_limit,  // rule pages (#363): RuleLock::over_limit
    goods_no_room,         // Modern (#365): the demolish tool cannot move a material pile, no free cell near it
    build_level,           // Modern (#400): the title of the rail / road tool's build-level strip
    count_,
};

// The text in the game's encoding: a mod's replacement (set_text_overrides) or the built-in text.
[[nodiscard]] std::string text(Text id, Language language);
// The text as written in the table (UTF-8, without mods), for the remake's own lettering (ui::draw_menu_label).
[[nodiscard]] std::string_view text_utf8(Text id, Language language);
// The built-in text, without mods (UTF-8).
[[nodiscard]] std::string_view builtin_text(Text id, Language language);

// The id of a text as mods name it in texts/<lang>.json "remake" ("bank_closed"); parse_text_id is the reverse.
[[nodiscard]] std::string_view text_id_name(Text id) noexcept;
[[nodiscard]] std::optional<Text> parse_text_id(std::string_view name) noexcept;

// Replacements of the remake's texts from the enabled cosmetic mods (issue #26), game encoding, per language; text()
// returns them from now on. Set by app::GameArt on every mod change (an empty map clears the language); thread-safe.
void set_text_overrides(Language language, std::map<Text, std::string> texts);
void clear_text_overrides();

// The language pack's texts (#269, game encoding; language_pack.hpp): used by text() for every language, after a mod's
// replacement and before the built-in text, so a key the pack lacks stays as built in. An empty map switches the pack
// off. Thread-safe.
void set_language_pack_texts(std::map<Text, std::string> texts);
// The placeholder digits ("12" for "%1 ... %2") of `text`, sorted.
[[nodiscard]] std::string text_placeholders(std::string_view text);

// Whether `game_text` may replace text `id`: only placeholders (%1..%9) the built-in text has; a message-box text must
// fit the box (ui::message_text_fits: at most 3 lines of 32 columns) and, when values are filled in or appended, be no
// longer than the longer built-in text; every other text (captions, buttons, menu rows) no longer than the longer
// built-in text. A reason with the values, nullopt when it may.
[[nodiscard]] std::optional<std::string> check_text_override(Text id, std::string_view game_text);
// Whether text `id` is shown in a message box (so it must fit it, in both languages: tested for every such text).
[[nodiscard]] bool is_message_text(Text id) noexcept;

// The checks of a mod's texts that need the game's rules (the game and `mod check` run them before using the texts):
// "remake" ids exist and fit (check_text_override); DIALH.TXT / DIALF.TXT messages wrap into the box like the
// original's own texts (ui::message_record_fits). Rejected entries are logged and dropped. Returns how many.
std::size_t check_mod_texts(mods::ModTexts& texts);
// The "remake" entries of checked `texts` as a table for set_text_overrides.
[[nodiscard]] std::map<Text, std::string> remake_overrides(const mods::ModTexts& texts);

// UTF-8 to the game's encoding: ASCII letters upper case, Ae/Oe/Ue (either case) -> 'f'/'g'/'h', sharp s -> "SS";
// other non-ASCII characters become '?'.
[[nodiscard]] std::string to_game_text(std::string_view utf8);

// A value (file or folder name, reason) for a message text (#184): to_game_text, every character outside A-Z 0-9 and
// space . , : ; - + ( ) / ! ? ' & % becomes '-' (the font has no backslash, underscore, ...), at most `max_chars`
// characters (longer: cut, ending in "..."). Never put a whole path into a message; log it instead.
[[nodiscard]] std::string to_message_value(std::string_view utf8, std::size_t max_chars = 32);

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
