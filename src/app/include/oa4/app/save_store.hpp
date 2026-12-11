#pragma once
// Modern save slots beyond the original's ten (#260, #263; docs/spec/formats/saves.md section 15): where autosaves,
// the quick save and the player's extra slots live, the per-slot metadata (name, map, company value, thumbnail) and
// the atomic write. Classic uses none of this: it writes SAV01..SAV10 in place like the original.
//
// Folders under the saves folder (user_data.hpp): SAVnn (player slots, SAV01..SAV10 are the original's), AUTO01..03
// (the autosave rotation) and QUICK. Each is a complete save folder (16 files + SAV marker + OPENA4.JSON) plus two
// files the original never reads: SLOT.JSON (this file's SlotMeta) and THUMB.PNG (a small picture of the map).
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/app/user_data.hpp"
#include "oa4/formats/palette.hpp"
#include "oa4/save/save_set.hpp"

namespace oa4::app {

inline constexpr std::string_view kSlotMetaFile = "SLOT.JSON";
inline constexpr std::string_view kSlotThumbFile = "THUMB.PNG";
inline constexpr std::uint32_t kThumbWidth = 64;
inline constexpr std::uint32_t kThumbHeight = 60;
inline constexpr unsigned kMaxLabelLength = 17;  // the name entry's limit (text_input.hpp)

enum class SlotKind : std::uint8_t { player, autosave, quick };

// One save place: a player slot 1..kModernSaveSlots, an autosave 1..kAutosaveSlots, or the quick save (index 1).
struct SlotId {
    SlotKind kind = SlotKind::player;
    unsigned index = 1;
    friend bool operator==(const SlotId&, const SlotId&) = default;
};
[[nodiscard]] std::filesystem::path slot_path(const UserDirs& dirs, SlotId id);

// What SLOT.JSON holds. Text is in the game's encoding like AV.DAT's names.
struct SlotMeta {
    std::string label;               // the player's name for the save ("" = none)
    std::string map_name;            // the map / company name at the time
    std::int64_t company_value = 0;  // equity in units of 10 DM (Spielinfo EIGENKAPITAL)
    std::string saved_at;            // UTC, "2026-12-08T10:30:00Z"
    std::uint64_t sequence = 0;      // grows with every autosave; the lowest is replaced next
    friend bool operator==(const SlotMeta&, const SlotMeta&) = default;
};
[[nodiscard]] std::string slot_meta_to_json(const SlotMeta& meta);
// nullopt for text that is not a JSON object; wrong or missing values read as empty / 0.
[[nodiscard]] std::optional<SlotMeta> slot_meta_from_json(std::string_view text);
[[nodiscard]] std::optional<SlotMeta> read_slot_meta(const std::filesystem::path& folder);
[[nodiscard]] std::string utc_timestamp();
// A SlotMeta::saved_at ("2026-12-08T10:30:00Z", UTC) as local time "YYYY-MM-DD hh:mm:ss" (the Modern list rows, #372);
// "" when the text is not a timestamp. The one place that formats it.
[[nodiscard]] std::string local_timestamp(std::string_view utc);

// A save folder is replaced as a whole: `write` fills a new folder next to `folder` (FOLDER.new), the metadata and
// thumbnail are added, then the old folder is renamed to FOLDER.old, the new one to FOLDER and the old one removed.
// A failure at any step leaves the old save in place (and the half-written folder removed); a crash between the two
// renames is repaired by recover_slot(). `thumbnail_png` may be empty. Returns false with the reason in `error`.
[[nodiscard]] bool write_slot_atomic(const std::filesystem::path& folder,
                                     const std::function<save::IoReport(const std::filesystem::path&)>& write,
                                     const SlotMeta& meta, std::span<const std::uint8_t> thumbnail_png,
                                     std::string* error);
// Puts FOLDER.old back when FOLDER is missing (the write was interrupted between its two renames) and removes a
// stale FOLDER.new. Returns true when something was repaired.
bool recover_slot(const std::filesystem::path& folder);

// The autosave slot (1..kAutosaveSlots) the next autosave replaces: an empty one first, else the oldest (lowest
// sequence), and the sequence number it gets.
struct AutosaveTarget {
    unsigned index = 1;
    std::uint64_t sequence = 1;
};
[[nodiscard]] AutosaveTarget next_autosave(const UserDirs& dirs);

// True when a game month change starts an autosave in `mode`: every month, or January, April, July and October.
[[nodiscard]] bool autosave_due(AutosaveMode mode, unsigned month) noexcept;

// The 64 x 60 picture of a map as PNG: every second cell of every second row from row 6 on, coloured by
// `colour_of(x, y)` through `palette` (the satellite map's colours, render/satellite.hpp).
[[nodiscard]] std::vector<std::uint8_t> make_thumbnail_png(const std::function<std::uint8_t(int x, int y)>& colour_of,
                                                           const formats::Palette& palette);

// The thumbnail of `folder` as `w` x `h` RGB triples (nearest neighbour), empty when there is none or it is damaged
// (logged at DEBUG: a save without a thumbnail is normal).
struct ThumbRgb {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<std::uint8_t> rgb;  // width * height * 3
};
[[nodiscard]] ThumbRgb read_thumbnail(const std::filesystem::path& folder, std::uint32_t w, std::uint32_t h);

// The 256 x 256 THUMB.PNG of an own map (the generator's preview, #431) as `w` x `h` RGB triples (box average), empty
// when there is none or it is not a 256 x 256 true-colour picture.
[[nodiscard]] ThumbRgb read_map_thumbnail(const std::filesystem::path& folder, std::uint32_t w, std::uint32_t h);

// "12.3M" style money for the slot lists: `units` of 10 DM, shown in DM with K / M / B (at most 7 characters).
[[nodiscard]] std::string compact_money(std::int64_t units);

}  // namespace oa4::app
