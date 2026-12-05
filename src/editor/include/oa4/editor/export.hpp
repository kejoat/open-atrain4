#pragma once
// Writers and export of the map editor (docs/design/map-editor.md 5.3, E5, E6, E8; roadmap M9.11):
//
//   export_map            a byte-valid MAPnn folder (13 files, MAP marker, OPENA4.JSON) for DOSBox and the remake
//   export_scenario_save  "scenario as save" (E6): the new game the remake would start, written as a SAVnn folder, so
//                         the original honours the remake-only start cash and date ("load game" instead of "new game")
//   copy_to_dosbox        copies a written map folder into a DOSBox drive-C slot C:\INFOGRAM\A4\MAPnn
//   export_package        a mod package (mod.json + maps/<folder>/ with the 13 files and map.json), folder or zip
//   import_package_map    opens a map of a mod package as a Document
//
// Every export runs the validator first and is refused while it reports errors (ExportResult::blocking). Targets are
// protected: nothing is ever written below original/cd or original/floppy, a folder holding a map the editor did not
// write (an original map, E8) is never overwritten, and an existing editor folder only with `overwrite`.
// Packages are refused for documents derived from an original map and for any file whose size and SHA-256 equal a
// known original game file (E5: "we do not ship original maps"; such documents stay local).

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
                                          unsigned slot, bool overwrite = false);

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
