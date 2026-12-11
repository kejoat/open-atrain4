#pragma once
// The editable map (docs/design/map-editor.md 3, 5): the single source of truth while editing. It holds the transport
// Network (map layers MB/MR/MH/MA/DB/DR/DC and the AT/AS/SB/AP/PB records), the AV image, the city model the
// validator reads (derived data rebuilt after every change, never stored), the map.json content of the sidecar and the
// provenance (E5: maps derived from the original maps stay local).
//
// Changes go only through execute() (commands.hpp), inside transactions; each committed transaction is one undo step
// (byte diff of the 13 files, history.hpp) and every operation is journaled (journal.hpp).
//
//   auto doc = Document::open("C:/.../MAP03", tables, report);
//   doc->begin("road");
//   doc->execute(SimCommand{sim::cmd::TrackDrag{...}});
//   doc->commit();
//   doc->undo();
//   doc->save(dirs.maps / "berlin-2");

#include <filesystem>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/editor/commands.hpp"
#include "oa4/editor/history.hpp"
#include "oa4/editor/journal.hpp"
#include "oa4/save/av_codec.hpp"
#include "oa4/save/json.hpp"
#include "oa4/save/save_set.hpp"
#include "oa4/sim/city/state.hpp"
#include "oa4/sim/commands/execute.hpp"
#include "oa4/sim/rules.hpp"
#include "oa4/sim/transport/network.hpp"
#include "oa4/sim/transport/tables.hpp"

namespace oa4::world {
struct GameTables;
}

namespace oa4::editor {

class EditorError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// EXE tables the shared sim functions read (copied from the player's _.EXE at run time; tests use synthetic ones).
struct Tables {
    sim::transport::Tables transport{};
    sim::city::CityTables city{};
};
// Copies the DGROUP windows and name templates; logs a warning when the transport tables are incomplete (the
// construction and vehicle commands then work on zeros).
[[nodiscard]] Tables tables_from_game(const world::GameTables& game);

// Where the document came from (E4, E5). Stored in OPENA4.JSON as map.provenance.
enum class Origin : std::uint8_t {
    blank,         // the spec template (E4 a): no original bytes inside, shareable
    original,      // a MAPnn/SAVnn folder without an editor provenance: treated as derived from an original map
    cleared_copy,  // E4 (b): a copy of a player's map with the content cleared (its AV fields stay): derived
    generated,     // the random map generator (mapgen): built from the blank template by commands, no original bytes,
                   // shareable
};
[[nodiscard]] std::string_view origin_name(Origin o) noexcept;

struct Provenance {
    Origin origin = Origin::blank;
    std::string base_sha256{};  // the 13 files of the source when it was first opened ("" for blank)
    std::string base_name{};    // the source's map name
    // E5: such documents may be edited and saved locally, never packaged or shared.
    [[nodiscard]] bool derived_from_original() const noexcept {
        return origin == Origin::original || origin == Origin::cleared_copy;
    }
};

// E7: one DC counter that did not equal the recount and was repaired on save. `index` is the DC.DAT word (rows 0..511
// DB types, 512.. DR track entries).
struct DcRepair {
    std::size_t index = 0;
    std::uint16_t stored = 0;
    std::uint16_t recount = 0;
};

enum class Refusal : std::uint8_t {
    none,
    invalid_argument,  // outside the format's ranges (cell, level, sprite, height, name)
    not_in_editor,     // a player command that has no meaning in the editor (bank, shares, pace)
    catalogue_full,    // the DB/DR setter found no free row
    table_full,        // a record table is full (subsidiaries: 512 entries)
    sim_refused,       // the sim command refused; see Result::sim
    occupied,          // terrain: a corner of a track/building cell would move (clear the cell first)
    terrain_conflict,  // terrain: the heights cannot be joined within the corner spread
};
[[nodiscard]] std::string_view refusal_name(Refusal r) noexcept;

struct Result {
    Refusal refusal = Refusal::none;
    sim::cmd::Result sim{};  // the sim command's result (sim commands only)
    std::string message{};   // why it was refused, with the values (log and status bar)
    [[nodiscard]] bool ok() const noexcept { return refusal == Refusal::none; }
};

// What a command would do (Document::try_command): its result and the cells whose map layers would change.
struct CommandPreview {
    Result result{};
    std::vector<MapCell> cells{};
};

class Document {
public:
    // Opens a MAPnn or SAVnn folder (kind detected). Every file issue is in `report`; throws EditorError when the
    // original would fail to load it or the buffers have the wrong size.
    [[nodiscard]] static std::unique_ptr<Document> open(const std::filesystem::path& folder, const Tables& tables,
                                                        save::IoReport& report);
    // A map whose files are already in memory (a map of a mod package, export.hpp). Every one of the 13 files must have
    // exactly its size (EditorError otherwise). Provenance blank (the package passed the original-file guard),
    // `map_info` becomes the map info; the document counts as unchanged (no land class recompute until edited).
    [[nodiscard]] static std::unique_ptr<Document> open_set(save::SaveSet set, const Tables& tables,
                                                            std::string_view label, save::Json map_info);
    // A new map from the spec template (E4 a): flat ground at level 3, empty catalogues and tables, `profile` (slot
    // 1..10) as scenario number, `name` as map name. Throws EditorError for a profile outside 1..10.
    [[nodiscard]] static std::unique_ptr<Document> create_blank(const Tables& tables, unsigned profile = 1,
                                                                std::string_view name = "NEW MAP");
    // A new map from `source` with the content cleared (E4 b): the template's map layers and empty records, the
    // source's AV fields with the subsidiaries cleared. Provenance: cleared_copy of the source.
    [[nodiscard]] static std::unique_ptr<Document> create_cleared_copy(const Document& source);

    Document(const Document&) = delete;
    Document& operator=(const Document&) = delete;
    Document(Document&&) = delete;
    Document& operator=(Document&&) = delete;
    ~Document();

    // --- state (read-only; change it through execute) ---
    [[nodiscard]] const sim::transport::Network& network() const noexcept { return *net_; }
    [[nodiscard]] const sim::transport::MapLayers& map() const noexcept { return net_->map; }
    [[nodiscard]] const save::AvImage& av() const noexcept { return av_; }
    [[nodiscard]] const sim::city::City& city() const noexcept { return *city_; }
    [[nodiscard]] const Provenance& provenance() const noexcept { return provenance_; }
    [[nodiscard]] bool is_save() const noexcept { return set_.is_save(); }
    [[nodiscard]] std::string name() const { return av_.name(); }
    // The map name for people: name() is in the game's text encoding (O umlaut is the letter 'g'), this is UTF-8
    // (#239).
    [[nodiscard]] std::string display_name() const;
    // The 13 files as they would be written now, then the catalogue extension (history.hpp; empty in the original's
    // format).
    [[nodiscard]] const FileImage& files() const noexcept { return image_; }
    // SHA-256 (hex) of the 13 files (and the catalogue extension, if any): equal states have equal hashes.
    [[nodiscard]] const std::string& state_hash() const noexcept { return hash_; }

    // The `map` object of OPENA4.JSON (name/description, author, license, remake-only options; design 5.3) without
    // `provenance` and `editor`, which save() writes. Not part of the undo history (scenario settings, M9.9).
    [[nodiscard]] const save::Json& map_info() const noexcept { return map_info_; }
    void set_map_info(save::Json info);
    // The map was produced by the generator from the blank template (provenance `generated`, still shareable). Only
    // valid on a document that has no derived provenance; refused otherwise.
    bool mark_generated();

    // --- unlimited catalogue (M9.16, E7: off by default) ---
    // On: the cell catalogue grows beyond 511 stacks; a map that uses more is saved with the remake-only extension
    // (save/catalogue_ext.hpp). A document opened from such a map has it on.
    [[nodiscard]] bool unlimited_catalogue() const noexcept { return net_->map.unlimited_catalogue; }
    // True while the map uses DB rows >= 512 (it is saved remake-only unless it can be compacted).
    [[nodiscard]] bool remake_only_catalogue() const noexcept { return net_->map.extended(); }
    // Switches the option. Off compacts the catalogue into DB.DAT's 512 rows first (one undo step "compact catalogue")
    // and is refused (catalogue_full, nothing changes) while more than 511 stacks are in use.
    Result set_unlimited_catalogue(bool on);

    // --- commands, transactions ---
    // Runs one command. Outside a transaction it is its own transaction (one undo step if it changed something).
    Result execute(const Command& c);
    // Dry run of a sim command or a track / station command of transport_commands.hpp on a copy of the model (cursor
    // previews, demolish); the document does not change and nothing is journaled. Other commands are refused with
    // invalid_argument.
    [[nodiscard]] CommandPreview try_command(const Command& c) const;
    // The same with the map layers the command would leave (`after`, not null): the editor's ghost preview.
    [[nodiscard]] CommandPreview try_command(const Command& c, sim::transport::MapLayers* after) const;
    // Groups the following commands into one undo step (a stroke or drag). Nested begin/commit pairs join the
    // outermost transaction.
    void begin(std::string label);
    // begin() for thousands of map-layer commands (the generator): the file image, state_hash() and the city statistics
    // are refreshed once at commit() instead of after every command, so files() and state_hash() are stale inside.
    // map() is always current. Joins an open transaction like begin() (then nothing is deferred).
    void begin_bulk(std::string label);
    // Ends the outermost transaction: records the byte diff as one undo step (none if nothing changed). Returns
    // false without a transaction.
    bool commit();
    // Discards every change since the outermost begin(). Returns false without a transaction.
    bool rollback();
    [[nodiscard]] bool in_transaction() const noexcept { return depth_ > 0; }

    // --- undo / redo (refused inside a transaction) ---
    bool undo();
    bool redo();
    [[nodiscard]] bool can_undo() const noexcept { return depth_ == 0 && history_.can_undo(); }
    [[nodiscard]] bool can_redo() const noexcept { return depth_ == 0 && history_.can_redo(); }
    [[nodiscard]] const History& history() const noexcept { return history_; }
    // Forgets every undo and redo step (the map stays as it is, the dirty state too). For a map that was just built by
    // the generator: the player's own editing starts with an empty history. Refused inside a transaction.
    bool clear_history();
    [[nodiscard]] const Journal& journal() const noexcept { return journal_; }

    // --- saving ---
    // True when the files or the map info differ from the last save/open (the history is kept across saves).
    [[nodiscard]] bool dirty() const noexcept { return hash_ != saved_hash_ || info_dirty_; }
    // E8: true when the game files differ from the folder the document was opened from (new documents count as
    // edited). Only edited documents get the land class recomputed on save; an unchanged one is never rewritten.
    [[nodiscard]] bool edited() const noexcept { return opened_hash_.empty() || hash_ != opened_hash_; }
    // Writes the folder (MAPnn style for a map, SAVnn for a save: the kind it was opened as) with OPENA4.JSON and
    // marks the document clean on success. A no-op save reproduces the source's game files byte for byte, and saving an
    // unchanged document over its own source folder writes nothing (E8). An edited document gets the land class (MR
    // bits 10-11) of the whole map recomputed first (E8 c); the document adopts the result.
    save::IoReport save(const std::filesystem::path& folder);
    // E7: the counters the last save() repaired (empty when none or no save yet). A map with the catalogue extension
    // is recounted silently instead (its counts are derived).
    [[nodiscard]] const std::vector<DcRepair>& dc_repairs() const noexcept { return dc_repairs_; }
    // The document as a SaveSet (the 16 files of the current state), e.g. for the new-game step (scenario.hpp).
    [[nodiscard]] save::SaveSet to_save_set() const;
    // Same files without changing the document (autosave, export copies); the land class is recomputed in the written
    // copy only (E8).
    save::IoReport write_copy(const std::filesystem::path& folder);
    // The set write_copy writes (game files with the E7/E8 adjustments of the copy, marker, OPENA4.JSON); the
    // exporters (export.hpp) start from it. The document does not change.
    [[nodiscard]] save::SaveSet written_set();
    // SHA-256 (hex) of the 13 map files of `set` and its catalogue extension, the same hash state_hash() gives for a
    // document in that state.
    [[nodiscard]] static std::string files_hash(const save::SaveSet& set);

    // Lines for the crash report (design 3): provenance, state hash, transaction, the last 20 journal entries.
    [[nodiscard]] std::vector<std::pair<std::string, std::string>> crash_info() const;

private:
    Document(const Tables& tables, save::SaveSet set);

    void load_model();                     // set_ -> network, AV, city (throws EditorError on wrong sizes)
    void refresh_image();                  // model -> image_ + hash_
    void restore(const FileImage& image);  // image -> model (undo/redo/rollback)
    void sync_city_to_av();                // subsidiaries and city indices -> AV raw
    void load_city_from_av();              // AV raw -> subsidiaries and city indices
    void rebuild_derived();                // city-block inputs and statistics (not stored)
    void sync_set();                       // model + map info + provenance -> set_
    Result run(const Command& c);
    // Recomputes the land class of all 256 blocks (E8). Returns true when MR changed; refresh_image() is the caller's.
    bool recompute_landclass();
    // E7: sets every DC counter that differs from the recount of MB/MR/DR to the recount; returns what changed.
    [[nodiscard]] static std::vector<DcRepair> repair_catalogue_counts(sim::transport::MapLayers& m);

    std::unique_ptr<sim::transport::Network> net_;
    std::unique_ptr<sim::city::City> city_;
    save::AvImage av_{};
    save::SaveSet set_;  // files the model does not cover (CE/CI/CJ, marker) and the sidecar
    sim::RuleOptions rules_{};
    Provenance provenance_{};
    save::Json map_info_ = save::Json::object();
    bool info_dirty_ = false;
    std::vector<DcRepair> dc_repairs_{};

    FileImage image_{};             // the files of the current state
    std::string hash_;              // state_hash()
    std::string saved_hash_;        // hash at the last save/open
    std::string opened_hash_;       // hash when opened from a folder ("" for new documents)
    std::filesystem::path source_;  // the folder it was opened from
    FileImage txn_base_{};          // image_ at the outermost begin()
    int depth_ = 0;
    bool bulk_ = false;  // begin_bulk: execute() skips the image refresh until commit()
    Step txn_{};

    History history_{};
    Journal journal_{};
};

}  // namespace oa4::editor
