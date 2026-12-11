#pragma once
// Writers and export of the map editor (docs/design/map-editor.md 5.3, E5, E6, E8; roadmap M9.11):
//
//   export_map            a byte-valid MAPnn folder (13 files, MAP marker, OPENA4.JSON) for DOSBox and the remake
//   export_scenario_save  "scenario as save" (E6): the new game the remake would start, written as a SAVnn folder, so
//                         the original honours the remake-only start cash and date ("load game" instead of "new game")
//   copy_to_dosbox        copies a written map folder into a DOSBox drive-C slot C:\INFOGRAM\A4\MAPnn
//   list_dosbox_slots     which MAPnn / SAVnn slots of a DOSBox drive C are free, own (editor) or the game's
//   backup_dosbox_slot    copies a slot folder to C:\INFOGRAM\BACKUP before it is replaced
//   export_scenario_save_to_dosbox  the "scenario as save" straight into a slot C:\INFOGRAM\A4\SAVnn
//   export_package        a mod package (mod.json + maps/<folder>/ with the 13 files and map.json), folder or zip
//   import_package_map    opens a map of a mod package as a Document
//
// Every export runs the validator first and is refused while it reports errors (ExportResult::blocking). Targets are
// protected: nothing is ever written below original/cd or original/floppy, a folder holding a map the editor did not
// write (an original map, E8) is never overwritten, and an existing editor folder only with `overwrite`.
// Packages are refused for documents derived from an original map and for any file whose size and SHA-256 equal a
// known original game file (E5: "we do not ship original maps"; such documents stay local).

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/editor/document.hpp"
#include "oa4/editor/validator.hpp"
#include "oa4/sim/rules.hpp"

namespace oa4::mods {
class OriginalFiles;
}

namespace oa4::editor {

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct ExportResult {
    bool ok = false;
    std::string message{};             // what was written, or why it was refused (with the values)
    std::vector<Finding> blocking{};   // validator errors that refused the export
    std::vector<std::string> notes{};  // hints that do not block (slot and profile differ, folder name, ...)
    std::filesystem::path written{};   // the folder or zip that was written
    std::string files_hash{};          // SHA-256 of the 13 map files written (Document::files_hash)
};

struct ExportOptions {
    ValidateOptions validate{};
    bool overwrite = false;  // replace an existing folder the editor wrote (never an original's)
};

// What a mod package export needs besides the document. Empty author / license fall back to the map info's "author"
// and "license"; the export is refused when neither is set.
struct PackageSettings {
    std::string mod_id{};  // default: "map_" + the folder name
    std::string version = "1.0.0";
    std::string author{};
    std::string license{};  // e.g. "CC-BY-4.0"
    std::string folder{};   // maps/<folder>; default: folder_name(map name); MAPnn is reserved
    bool zip = false;       // write a .zip instead of a folder
};

struct PackageMap {
    std::string folder{};  // as spelled in the package
    std::string name{};    // UTF-8, English name if there is one
};
// NOLINTEND(readability-redundant-member-init)

// Why `target` may not be written, or nullopt. Refused: a path below original/cd or original/floppy, a folder that
// holds a map without an editor provenance (an original map), an existing non-empty folder or file without `overwrite`.
[[nodiscard]] std::optional<std::string> check_export_target(const std::filesystem::path& target, bool overwrite);

// The MAPnn folder: 13 files with their exact sizes, the MAP marker and OPENA4.JSON. A save document is written as a
// map (CE/CI/CJ dropped). Checked afterwards with validate_folder.
[[nodiscard]] ExportResult export_map(Document& doc, const std::filesystem::path& folder,
                                      const ExportOptions& options = {});

// The SAVnn folder (16 files + SAV marker + OPENA4.JSON): the new game of saves.md 11 with the document's remake-only
// start cash and date (scenario.hpp), so DOSBox loads exactly that start. Refused for invalid options or a profile
// outside 1..10.
[[nodiscard]] ExportResult export_scenario_save(Document& doc, const std::filesystem::path& folder,
                                                const ExportOptions& options = {}, const sim::RuleOptions& rules = {});

// <drive_c>/INFOGRAM/A4/MAPnn.
[[nodiscard]] std::filesystem::path dosbox_slot_folder(const std::filesystem::path& drive_c, unsigned slot);
// Copies the 13 files, the MAP marker and OPENA4.JSON of `map_folder` (a written map folder that passes
// validate_folder) into the DOSBox slot `slot` (1..10). `drive_c` must hold the installed game (INFOGRAM/A4).
[[nodiscard]] ExportResult copy_to_dosbox(const std::filesystem::path& map_folder, const std::filesystem::path& drive_c,
                                          unsigned slot, bool overwrite = false, bool backup = false);

enum class SlotKind : std::uint8_t { map, save };
enum class SlotState : std::uint8_t {
    empty,     // no folder, or a folder without AV.DAT (the game ships empty SAVnn folders)
    own,       // written by the editor or the map generator (OPENA4.JSON provenance): may be replaced after asking
    original,  // a map or save the editor did not write: never replaced (E8)
};
struct DosboxSlot {
    unsigned slot = 0;               // 1..10
    std::filesystem::path folder{};  // <drive_c>/INFOGRAM/A4/MAPnn or SAVnn
    SlotState state = SlotState::empty;
    std::string name{};    // UTF-8 map name (empty slots: empty)
    unsigned profile = 0;  // scenario profile a map gets in this slot = the slot number (maps only)
};
// The ten slots of `kind`, in order. A drive C without INFOGRAM\A4 gives ten empty slots.
[[nodiscard]] std::vector<DosboxSlot> list_dosbox_slots(const std::filesystem::path& drive_c,
                                                        SlotKind kind = SlotKind::map);
// <drive_c>/INFOGRAM/A4/SAVnn.
[[nodiscard]] std::filesystem::path dosbox_save_folder(const std::filesystem::path& drive_c, unsigned slot);
// Copies the slot folder (if it holds files) to <drive_c>/INFOGRAM/BACKUP/<MAPnn|SAVnn>-<date>-<time>[-n]. The result's
// `written` is the backup folder; ok with an empty `written` when there was nothing to save.
[[nodiscard]] ExportResult backup_dosbox_slot(const std::filesystem::path& drive_c, unsigned slot,
                                              SlotKind kind = SlotKind::map);
// The "scenario as save" (export_scenario_save) written into <drive_c>/INFOGRAM/A4/SAVnn, with the same guards as the
// map copy: never over a save of the player (E8), an existing own save only with `options.overwrite`, `backup` copies
// it first.
[[nodiscard]] ExportResult export_scenario_save_to_dosbox(Document& doc, const std::filesystem::path& drive_c,
                                                          unsigned slot, const ExportOptions& options = {},
                                                          bool backup = false, const sim::RuleOptions& rules = {});

struct DosboxExportOptions {
    ValidateOptions validate{};
    bool replace = false;                 // replace an own map (never an original's) in the slot; the caller asked
    bool backup = false;                  // copy the replaced folder to INFOGRAM\\BACKUP first
    std::optional<unsigned> save_slot{};  // also write the scenario as save SAVnn (start cash and date)
};
// Map + optional save into a DOSBox drive C in one go: the map is written to `staging` (a scratch folder, replaced),
// checked, and copied into MAPnn; then the SAVnn follows. Stops at the first refusal; `notes` carry both parts.
[[nodiscard]] ExportResult export_to_dosbox(Document& doc, const std::filesystem::path& drive_c, unsigned slot,
                                            const std::filesystem::path& staging,
                                            const DosboxExportOptions& options = {});

// Writes the mod package to `out` (a folder, or a .zip with PackageSettings::zip) and checks it with the package reader
// and `originals` (what `openA4-cli mod validate` does).
[[nodiscard]] ExportResult export_package(Document& doc, const std::filesystem::path& out,
                                          const PackageSettings& settings, const mods::OriginalFiles& originals,
                                          const ExportOptions& options = {});

// True for a .zip file or a folder with a mod.json.
[[nodiscard]] bool looks_like_package(const std::filesystem::path& path);
// The maps of a package (sorted by folder). Throws EditorError when the package is not usable.
[[nodiscard]] std::vector<PackageMap> package_maps(const std::filesystem::path& package,
                                                   const mods::OriginalFiles& originals);
// Opens maps/<folder>/ of a package (`folder` empty: the only map). The map info gets the description and the
// remake-only options of map.json. Throws EditorError with the reason.
[[nodiscard]] std::unique_ptr<Document> import_package_map(const std::filesystem::path& package,
                                                           std::string_view folder, const Tables& tables,
                                                           const mods::OriginalFiles& originals);

}  // namespace oa4::editor
