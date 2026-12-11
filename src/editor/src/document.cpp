#include "oa4/editor/document.hpp"

#include <algorithm>
#include <exception>
#include <format>
#include <type_traits>
#include <utility>

#include "oa4/core/log.hpp"
#include "oa4/core/sha256.hpp"
#include "oa4/core/version.hpp"
#include "oa4/editor/catalogue.hpp"
#include "oa4/editor/tower.hpp"
#include "oa4/editor/transport_tools.hpp"
#include "oa4/formats/font.hpp"
#include "oa4/save/catalogue_ext.hpp"
#include "oa4/save/sidecar.hpp"
#include "oa4/sim/city/growth.hpp"
#include "oa4/sim/transport/movement.hpp"
#include "oa4/world/game_tables.hpp"
#include "super_project_detail.hpp"
#include "template.hpp"
#include "transport_detail.hpp"
#include "vehicle_detail.hpp"

namespace oa4::editor {

std::string Document::display_name() const {
    return formats::game_text_to_utf8(name());
}
namespace {

namespace tr = sim::transport;
using save::SaveFile;

template <class... Ts>
struct Overloaded : Ts... {
    using Ts::operator()...;
};

// AV offsets of the city fields the editor keeps in step with the city model (saves.md 4.2 "Subsidiaries").
constexpr std::size_t kAvSubCounter = 0x0194;
constexpr std::size_t kAvSubLast = 0x0594;
constexpr std::size_t kAvSubCell = 0x0994;  // y (lo), x (hi)
constexpr std::size_t kAvCategoryCounts = 0x0E14;

constexpr std::size_t kCrashJournalLines = 20;
// Largest start value of a loan or the Stammkapital: stored x 4, and five loans together stay below 2^31.
constexpr std::int32_t kMaxStartMoney = 100'000'000;

std::vector<std::uint8_t> u16_le(const std::vector<std::uint16_t>& words) {
    std::vector<std::uint8_t> out(words.size() * 2);
    for (std::size_t i = 0; i < words.size(); ++i) {
        out[2 * i] = static_cast<std::uint8_t>(words[i] & 0xFFU);
        out[2 * i + 1] = static_cast<std::uint8_t>(words[i] >> 8U);
    }
    return out;
}

std::string hash_of(const FileImage& image) {
    Sha256 h;
    for (const auto& f : image) {
        h.update(f);
    }
    return to_hex(h.finish());
}

Origin origin_from(std::string_view s) {
    if (s == "blank") {
        return Origin::blank;
    }
    if (s == "cleared_copy") {
        return Origin::cleared_copy;
    }
    if (s == "generated") {
        return Origin::generated;
    }
    return Origin::original;  // unknown values are treated as derived (E5: never share by mistake)
}

Result refuse(Refusal r, std::string message) {
    Result out;
    out.refusal = r;
    out.message = std::move(message);
    return out;
}

bool inside(std::int32_t x, std::int32_t y) noexcept {
    return tr::MapLayers::inside(x, y);
}

// A player command in free mode on the target (the document's model or a dry-run copy).
Result run_sim(const SimCommand& s, const sim::cmd::Target& t) {
    if (!allowed_in_editor(s.command)) {
        return refuse(
            Refusal::not_in_editor,
            std::format("'{}' changes no map content and is not available in the editor", sim::cmd::name(s.command)));
    }
    Result r;
    r.sim = sim::cmd::apply(s.command, t, true);
    if (!r.sim.ok()) {
        r.refusal = Refusal::sim_refused;
        r.message = std::format("{}: refused ({}, message {:#x}/{:#x}, code {})", sim::cmd::to_string(s.command),
                                sim::cmd::reason_name(r.sim.reason), r.sim.message_a, r.sim.message_b, r.sim.code);
        if (r.sim.message_a == 0x23 && r.sim.message_b == 0xD1) {  // the game's "catalogue full" message
            r.refusal = Refusal::catalogue_full;
            r.message = catalogue_full_message(t.net->map, sim::cmd::to_string(s.command));
        }
    }
    return r;
}

}  // namespace

std::string_view origin_name(Origin o) noexcept {
    switch (o) {
        case Origin::blank:
            return "blank";
        case Origin::original:
            return "original";
        case Origin::cleared_copy:
            return "cleared_copy";
        case Origin::generated:
            return "generated";
    }
    return "original";
}

std::string_view refusal_name(Refusal r) noexcept {
    switch (r) {
        case Refusal::none:
            return "none";
        case Refusal::invalid_argument:
            return "invalid_argument";
        case Refusal::not_in_editor:
            return "not_in_editor";
        case Refusal::catalogue_full:
            return "catalogue_full";
        case Refusal::table_full:
            return "table_full";
        case Refusal::sim_refused:
            return "sim_refused";
        case Refusal::occupied:
            return "occupied";
        case Refusal::terrain_conflict:
            return "terrain_conflict";
    }
    return "?";
}

Tables tables_from_game(const world::GameTables& game) {
    Tables t;
    for (const world::DgroupWindow& w : game.transport.windows) {
        t.transport.load(w.ds, w.bytes);
    }
    for (const world::DgroupWindow& w : game.city_windows) {
        t.city.load(w.ds, w.bytes);
    }
    if (!game.transport.train_name_template.empty()) {
        t.transport.train_name_template = game.transport.train_name_template;
    }
    if (!game.transport.station_name_template.empty()) {
        t.transport.station_name_template = game.transport.station_name_template;
    }
    if (!game.transport.stop_name_template.empty()) {
        t.transport.stop_name_template = game.transport.stop_name_template;
    }
    if (!t.transport.fully_loaded() || !t.city.fully_loaded()) {
        OA4_LOG_WARN("editor",
                     "the executable's tables are incomplete (transport {}, city {}); construction and "
                     "vehicle commands work on zeros",
                     t.transport.fully_loaded() ? "complete" : "incomplete",
                     t.city.fully_loaded() ? "complete" : "incomplete");
    }
    return t;
}

Document::Document(const Tables& tables, save::SaveSet set)
    : net_(std::make_unique<tr::Network>()), set_(std::move(set)) {
    net_->tables = tables.transport;
    // The editor places up to 30 buses (#382); a map that uses buses 21..30 needs tweak.more_buses in the game (#377).
    net_->rules.tweak.more_buses = true;
    rules_.tweak.more_buses = true;
    city_ = std::make_unique<sim::city::City>(*net_);
    city_->tables = tables.city;
    city_->init_from_tables();
    load_model();
}

Document::~Document() = default;

std::unique_ptr<Document> Document::open(const std::filesystem::path& folder, const Tables& tables,
                                         save::IoReport& report) {
    OA4_LOG_SCOPE("Document::open", "folder={}", log::path_str(folder));
    save::SaveSet set;
    try {
        set = save::SaveSet::read(folder, save::SetKind::detect, report);
    } catch (const std::exception& e) {
        throw EditorError(std::format("{} cannot be opened: {}", log::path_str(folder), e.what()));
    }
    if (report.original_failed) {
        throw EditorError(std::format("{} cannot be opened: {}", log::path_str(folder), report.summary()));
    }
    if (!report.ok()) {
        OA4_LOG_WARN("editor.io", "{}: {}", log::path_str(folder), report.summary());
    }
    std::unique_ptr<Document> doc(new Document(tables, std::move(set)));
    // map.json content and provenance from OPENA4.JSON (design 5.3); a folder without them is an original map (E5).
    doc->provenance_ = {.origin = Origin::original, .base_sha256 = doc->hash_, .base_name = doc->name()};
    if (const auto& sc = doc->set_.sidecar_opt()) {
        if (const save::Json* m = sc->unknown.find("map"); m != nullptr && m->is_object()) {
            for (std::size_t i = 0; i < m->keys().size(); ++i) {
                const std::string& key = m->keys()[i];
                if (key != "provenance" && key != "editor") {
                    doc->map_info_.set(key, m->items()[i]);
                }
            }
            if (const save::Json* p = m->find("provenance"); p != nullptr && p->is_object()) {
                if (const save::Json* o = p->find("origin")) {
                    doc->provenance_.origin = origin_from(o->as_string());
                }
                if (const save::Json* h = p->find("base_sha256")) {
                    doc->provenance_.base_sha256 = h->as_string();
                }
                if (const save::Json* n = p->find("base_name")) {
                    doc->provenance_.base_name = n->as_string();
                }
            }
        }
    }
    doc->saved_hash_ = doc->hash_;
    doc->opened_hash_ = doc->hash_;
    doc->source_ = folder;
    doc->journal_.set_base(doc->hash_);
    OA4_LOG_INFO("editor.io", "opened {} '{}' from {} ({}, {}): hash {}", doc->is_save() ? "save" : "map",
                 doc->display_name(), log::path_str(folder), origin_name(doc->provenance_.origin),
                 doc->provenance_.derived_from_original() ? "local only" : "shareable", doc->hash_);
    return doc;
}

std::unique_ptr<Document> Document::open_set(save::SaveSet set, const Tables& tables, std::string_view label,
                                             save::Json map_info) {
    OA4_LOG_SCOPE("Document::open_set", "source={}", label);
    for (std::size_t f = 0; f < save::kMapFileCount; ++f) {
        const auto& spec = save::file_spec(static_cast<SaveFile>(f));
        if (set.file(spec.id).size() != spec.size) {
            throw EditorError(std::format("{}: {} has {} bytes, the game needs exactly {}", label, spec.name,
                                          set.file(spec.id).size(), spec.size));
        }
    }
    set.clear_sidecar();  // provenance and map info come from the caller, never from the source's files
    std::unique_ptr<Document> doc(new Document(tables, std::move(set)));
    doc->provenance_ = {.origin = Origin::blank, .base_sha256 = {}, .base_name = {}};
    if (map_info.is_object()) {
        doc->map_info_ = std::move(map_info);
    }
    doc->saved_hash_ = doc->hash_;
    doc->opened_hash_ = doc->hash_;
    doc->journal_.set_base(doc->hash_);
    OA4_LOG_INFO("editor.io", "opened '{}' from {}: hash {}", doc->display_name(), label, doc->hash_);
    return doc;
}

std::unique_ptr<Document> Document::create_blank(const Tables& tables, unsigned profile, std::string_view name) {
    OA4_LOG_SCOPE("Document::create_blank", "profile={} name={}", profile, name);
    if (profile < 1 || profile > 10) {
        throw EditorError(std::format("new map: profile {} outside 1..10 (it is the MAPnn slot number)", profile));
    }
    save::SaveSet set(save::SetKind::map);
    set.set_save(false);
    detail::write_blank_map(set);
    set.file(SaveFile::av) = detail::blank_av(profile, name);
    set.set_marker("MAP", {});
    std::unique_ptr<Document> doc(new Document(tables, std::move(set)));
    doc->provenance_ = {.origin = Origin::blank, .base_sha256 = {}, .base_name = {}};
    doc->saved_hash_ = doc->hash_;  // untouched = unmodified (#349); the first edit makes it dirty
    doc->journal_.set_base(doc->hash_);
    OA4_LOG_INFO("editor", "new blank map '{}' (profile {}): hash {}", doc->name(), profile, doc->hash_);
    return doc;
}

std::unique_ptr<Document> Document::create_cleared_copy(const Document& source) {
    OA4_LOG_SCOPE("Document::create_cleared_copy", "source={} hash={}", source.name(), source.hash_);
    save::SaveSet set(save::SetKind::map);
    set.set_save(false);
    detail::write_blank_map(set);
    std::vector<std::uint8_t> av = source.image_[static_cast<std::size_t>(SaveFile::av)];
    detail::clear_av_content(av);
    set.file(SaveFile::av) = std::move(av);
    set.set_marker("MAP", {});
    Tables tables{.transport = source.net_->tables, .city = source.city_->tables};
    std::unique_ptr<Document> doc(new Document(tables, std::move(set)));
    doc->provenance_ =
        source.provenance_.derived_from_original()
            ? Provenance{.origin = Origin::cleared_copy,
                         .base_sha256 = source.provenance_.base_sha256,
                         .base_name =
                             source.provenance_.base_name.empty() ? source.name() : source.provenance_.base_name}
            : Provenance{.origin = Origin::blank, .base_sha256 = {}, .base_name = {}};
    doc->map_info_ = source.map_info_;
    doc->saved_hash_ = doc->hash_;
    doc->journal_.set_base(doc->hash_);
    OA4_LOG_INFO("editor", "new map from '{}' with the content cleared ({}): hash {}", source.name(),
                 origin_name(doc->provenance_.origin), doc->hash_);
    return doc;
}

void Document::load_model() {
    // The editor opens maps with the remake-only catalogue extension (M9.16); they switch the option on.
    if (const auto problem = save::load_map_layers(set_, net_->map, true)) {
        throw EditorError(*problem);
    }
    if (!set_.read_network(*net_)) {
        throw EditorError("the transport records have the wrong size (see the log)");
    }
    rules_.tweak.unlimited_catalogue = net_->map.unlimited_catalogue;
    try {
        av_ = set_.av();
    } catch (const std::exception& e) {
        throw EditorError(std::format("AV.DAT cannot be decoded: {}", e.what()));
    }
    tr::sync_economy(*net_, av_.state);
    load_city_from_av();
    rebuild_derived();
    refresh_image();
    // The model must reproduce the files it was read from, or a no-op save would change them.
    for (std::size_t f = 0; f < save::kMapFileCount; ++f) {
        if (image_[f] != set_.file(static_cast<SaveFile>(f))) {
            OA4_LOG_ERROR("editor.io", "{} does not round-trip through the model; saving will change it",
                          save::file_spec(static_cast<SaveFile>(f)).name);
        }
    }
}

void Document::load_city_from_av() {
    sim::city::Subsidiaries& subs = city_->state.subs;
    const auto& raw = av_.raw;
    const auto w = [&raw](std::size_t off) { return static_cast<std::uint16_t>(raw[off] | (raw[off + 1] << 8U)); };
    for (std::size_t i = 0; i < sim::city::kSubsidiaries; ++i) {
        subs.counter[i] = w(kAvSubCounter + 2 * i);
        subs.last[i] = w(kAvSubLast + 2 * i);
        subs.y[i] = raw[kAvSubCell + 2 * i];
        subs.x[i] = raw[kAvSubCell + 2 * i + 1];
    }
    for (std::size_t c = 0; c < sim::city::kCategories; ++c) {
        subs.count[c] = w(kAvCategoryCounts + 2 * c);
    }
    city_->state.scenario = av_.scenario();
}

void Document::sync_city_to_av() {
    const sim::city::Subsidiaries& subs = city_->state.subs;
    auto& raw = av_.raw;
    const auto put = [&raw](std::size_t off, std::uint16_t v) {
        raw[off] = static_cast<std::uint8_t>(v & 0xFFU);
        raw[off + 1] = static_cast<std::uint8_t>(v >> 8U);
    };
    for (std::size_t i = 0; i < sim::city::kSubsidiaries; ++i) {
        put(kAvSubCounter + 2 * i, subs.counter[i]);
        put(kAvSubLast + 2 * i, subs.last[i]);
        raw[kAvSubCell + 2 * i] = subs.y[i];
        raw[kAvSubCell + 2 * i + 1] = subs.x[i];
    }
    for (std::size_t c = 0; c < sim::city::kCategories; ++c) {
        put(kAvCategoryCounts + 2 * c, subs.count[c]);
    }
}

void Document::rebuild_derived() {
    // City-block inputs and statistics are derived (city-and-market.md 1.9) and never stored; the rebuild also writes
    // GameState fields, so it runs on a copy to keep the AV image untouched.
    sim::GameState scratch = av_.state;
    sim::city::rebuild_on_load(*city_, scratch);
}

// The sidecar's "extra_buses" object from its image slot (#382): set when the slot has it, removed otherwise.
static void store_extra_buses(save::SaveSet& set, const FileImage& image) {
    const auto& bytes = image[kExtraBusesImageSlot];
    if (bytes.empty()) {
        if (set.has_sidecar()) {
            (void)set.sidecar().unknown.erase(save::kExtraBusesKey);
        }
        return;
    }
    set.sidecar().unknown.set(std::string{save::kExtraBusesKey},
                              save::Json::parse({reinterpret_cast<const char*>(bytes.data()), bytes.size()}));
}

void Document::refresh_image() {
    sync_city_to_av();
    const tr::MapLayers& m = net_->map;
    const auto at = [](SaveFile f) { return static_cast<std::size_t>(f); };
    image_[at(SaveFile::mb)] = m.mb;
    image_[at(SaveFile::mr)] = u16_le(m.mr);
    image_[at(SaveFile::mh)] = m.mh;
    image_[at(SaveFile::ma)] = m.ma;
    image_[at(SaveFile::dc)] = u16_le(m.dc);
    image_[at(SaveFile::db)].assign(m.db.begin(),
                                    m.db.begin() + static_cast<std::ptrdiff_t>(tr::kCellTypes * tr::kDbLevels));
    image_[at(SaveFile::dr)] = m.dr;
    image_[at(SaveFile::ap)] = net_->ap;
    image_[at(SaveFile::pb)] = net_->pb;
    const auto as = net_->stations.raw();
    image_[at(SaveFile::as)].assign(as.begin(), as.end());
    const auto sb = net_->bus_stops.raw();
    image_[at(SaveFile::sb)].assign(sb.begin(), sb.end());
    image_[at(SaveFile::at)] = net_->at_bytes();
    image_[at(SaveFile::av)] = save::encode_av(av_, save::AvWriteMode::preserve);
    image_[kCatalogueImageSlot] = m.extension_bytes();
    image_[kPieceImageSlot] = m.piece_bytes();
    // Buses 21..30 (#382): AT.DAT holds 52 records, the rest travels as the sidecar object (also through undo).
    image_[kExtraBusesImageSlot].clear();
    if (const save::Json extra = save::extra_buses_to_json(*net_); extra.is_object()) {
        const std::string text = extra.dump(false);
        image_[kExtraBusesImageSlot].assign(text.begin(), text.end());
    }
    hash_ = hash_of(image_);
}

void Document::restore(const FileImage& image) {
    const auto f = [&image](SaveFile s) -> const std::vector<std::uint8_t>& {
        return image[static_cast<std::size_t>(s)];
    };
    if (!net_->map.load_raw(f(SaveFile::mb), f(SaveFile::mr), f(SaveFile::mh), f(SaveFile::ma), f(SaveFile::db),
                            f(SaveFile::dr), f(SaveFile::dc)) ||
        !net_->map.load_extension(image[kCatalogueImageSlot]) || !net_->map.load_piece_bytes(image[kPieceImageSlot]) ||
        !net_->load_records(f(SaveFile::at), f(SaveFile::as), f(SaveFile::sb), f(SaveFile::ap), f(SaveFile::pb))) {
        // Sizes never change during editing; this is a programming error.
        OA4_LOG_FATAL("editor", "restore: buffer sizes changed; the document is inconsistent");
        throw EditorError("undo data does not fit the document (see the log)");
    }
    if (const auto& extra = image[kExtraBusesImageSlot]; !extra.empty()) {
        try {
            (void)save::apply_extra_buses(
                save::Json::parse({reinterpret_cast<const char*>(extra.data()), extra.size()}), *net_);
        } catch (const std::exception& e) {
            OA4_LOG_FATAL("editor", "restore: the extra buses cannot be read: {}", e.what());
            throw EditorError("undo data does not fit the document (see the log)");
        }
    }
    av_ = save::decode_av(f(SaveFile::av));
    if (net_->map.extended() && !net_->map.unlimited_catalogue) {
        // Redo of an edit made with the option on, after it was switched off: the state needs it again.
        net_->map.unlimited_catalogue = true;
        rules_.tweak.unlimited_catalogue = true;
        OA4_LOG_INFO("editor", "the restored state uses {} DB rows: unlimited catalogue switched on again",
                     net_->map.cell_types());
    }
    tr::sync_economy(*net_, av_.state);
    load_city_from_av();
    rebuild_derived();
    refresh_image();
    if (image_ != image) {
        OA4_LOG_ERROR("editor", "restore: the model does not reproduce the restored files (hash {})", hash_);
    }
}

bool Document::clear_history() {
    if (depth_ > 0) {
        OA4_LOG_WARN("editor", "clear_history refused inside the transaction '{}'", txn_.label);
        return false;
    }
    OA4_LOG_DEBUG("editor", "history cleared ({} steps dropped)", history_.steps().size());
    history_.clear();
    return true;
}

bool Document::mark_generated() {
    if (provenance_.derived_from_original()) {
        OA4_LOG_ERROR("editor", "mark_generated refused: '{}' is derived from an original map ({})", display_name(),
                      origin_name(provenance_.origin));
        return false;
    }
    if (provenance_.origin != Origin::generated) {
        provenance_ = {.origin = Origin::generated, .base_sha256 = {}, .base_name = {}};
        info_dirty_ = true;
    }
    return true;
}

void Document::set_map_info(save::Json info) {
    if (!info.is_object()) {
        OA4_LOG_ERROR("editor", "map info must be a JSON object; ignored");
        return;
    }
    if (info != map_info_) {
        map_info_ = std::move(info);
        info_dirty_ = true;
    }
}

Result Document::run(const Command& c) {
    tr::MapLayers& m = net_->map;
    return std::visit(
        Overloaded{
            [&](const SimCommand& s) -> Result {
                return run_sim(s, {.state = &av_.state,
                                   .rules = &rules_,
                                   .net = net_.get(),
                                   .city = city_.get(),
                                   .controls = nullptr});
            },
            [&](const SetPortal& e) { return detail::run_transport(e, *net_); },
            [&](const SetTrackPiece& e) { return detail::run_transport(e, *net_); },
            [&](const SetStopName& e) { return detail::run_transport(e, *net_); },
            [&](const RepairJunctions& e) { return detail::run_transport(e, *net_); },
            [&](const SetVehicleName& e) {
                return detail::run_vehicle(e, {.state = &av_.state,
                                               .rules = &rules_,
                                               .net = net_.get(),
                                               .city = city_.get(),
                                               .controls = nullptr});
            },
            [&](const SetJunctionChoice& e) { return detail::run_vehicle(e, *net_); },
            [&](const SetSuperProject& e) { return detail::run_super_project(e, *net_, av_.state); },
            [&](const ClearSuperProject& e) { return detail::run_super_project(e, *net_, av_.state); },
            [&](const SetHeight& e) -> Result {
                if (!inside(e.x, e.y) || e.height < 0 || e.height > 63) {
                    return refuse(Refusal::invalid_argument,
                                  std::format("set_height ({}, {}) = {}: cell outside the map or height outside 0..63",
                                              e.x, e.y, e.height));
                }
                std::uint8_t& h = m.mh[tr::MapLayers::index(e.x, e.y)];
                h = static_cast<std::uint8_t>((h & 0xC0U) | static_cast<unsigned>(e.height));
                return {};
            },
            [&](const SetCellSprite& e) -> Result {
                if (!inside(e.x, e.y) || e.level < 0 || e.level >= tr::kDbLevels || e.sprite < 0 || e.sprite > 0xFF) {
                    return refuse(Refusal::invalid_argument,
                                  std::format("set_cell_sprite ({}, {}) L{} = {:#x}: outside the map, levels 0..15 or "
                                              "sprites 0..255",
                                              e.x, e.y, e.level, e.sprite));
                }
                if (!m.set_cell_sprite(e.x, e.y, e.level, static_cast<std::uint8_t>(e.sprite))) {
                    return refuse(Refusal::catalogue_full,
                                  std::format("set_cell_sprite ({}, {}) L{} = {:#x}: the cell catalogue is full ({} of "
                                              "511 types in use)",
                                              e.x, e.y, e.level, e.sprite, m.used_cell_types()));
                }
                return {};
            },
            [&](const SetTrackSprite& e) -> Result {
                if (!inside(e.x, e.y) || e.level < 0 || e.level >= tr::kDrLevels || e.sprite < 0 || e.sprite > 0xFF) {
                    return refuse(Refusal::invalid_argument,
                                  std::format("set_track_sprite ({}, {}) L{} = {:#x}: outside the map, levels 0..11 or "
                                              "sprites 0..255",
                                              e.x, e.y, e.level, e.sprite));
                }
                if (!m.set_track_sprite(e.x, e.y, e.level, static_cast<std::uint8_t>(e.sprite))) {
                    return refuse(Refusal::catalogue_full,
                                  std::format("set_track_sprite ({}, {}) L{} = {:#x}: the track catalogue is full", e.x,
                                              e.y, e.level, e.sprite));
                }
                return {};
            },
            [&](const SetBuildingState& e) -> Result {
                if (!inside(e.x, e.y) || e.value < 0 || e.value > 0xFF) {
                    return refuse(Refusal::invalid_argument,
                                  std::format("set_building_state ({}, {}) = {}: outside the map or not a byte", e.x,
                                              e.y, e.value));
                }
                m.ma[tr::MapLayers::index(e.x, e.y)] = static_cast<std::uint8_t>(e.value);
                return {};
            },
            [&](const SetCellStack& e) { return detail::run_catalogue(e, *city_); },
            [&](const SetCropStage& e) { return detail::run_catalogue(e, *city_); },
            [&](const SetMaterialPile& e) { return detail::run_catalogue(e, *city_); },
            [&](const PlaceFactory& e) { return detail::run_catalogue(e, *city_); },
            [&](const AddSubsidiary& e) { return detail::run_catalogue(e, *city_); },
            [&](const RemoveSubsidiary& e) { return detail::run_catalogue(e, *city_); },
            [&](const SetTower& e) { return detail::run_tower(e, *city_); },
            [&](const RemoveTower& e) { return detail::run_tower(e, *city_); },
            [&](const SetMapName& e) -> Result {
                const bool printable = std::ranges::all_of(e.name, [](char ch) { return ch >= 0x20 && ch <= 0x7E; });
                if (e.name.size() > save::av::name_size || !printable) {
                    return refuse(Refusal::invalid_argument,
                                  std::format("set_map_name \"{}\": at most 16 printable ASCII characters", e.name));
                }
                detail::write_av_name(av_.raw, e.name);
                return {};
            },
            [&](const SetScenarioProfile& e) -> Result {
                if (e.slot < 1 || e.slot > 10) {
                    return refuse(Refusal::invalid_argument,
                                  std::format("set_scenario_profile {}: the slot is 1..10", e.slot));
                }
                av_.set_word(save::av::scenario, static_cast<std::uint16_t>(e.slot));
                return {};
            },
            [&](const SetStartCamera& e) -> Result {
                if (e.window < 0 || e.window > 1 || e.x < 0 || e.x > 127 || e.y < 0 || e.y > 127 || e.zoom < 1 ||
                    e.zoom > 2 || e.level < 0 || e.level > 15) {
                    return refuse(Refusal::invalid_argument,
                                  std::format("set_start_camera window {} ({}, {}) zoom {} level {}: window 0..1, cell "
                                              "0..127, zoom 1..2, level 0..15",
                                              e.window, e.x, e.y, e.zoom, e.level));
                }
                const auto w = static_cast<std::size_t>(e.window);
                av_.set_word(0x003E + 2 * w, static_cast<std::uint16_t>(e.x));
                av_.set_word(0x0042 + 2 * w, static_cast<std::uint16_t>(e.y));
                av_.set_word(0x0054 + 2 * w, static_cast<std::uint16_t>(e.zoom));
                av_.set_word(0x005C + 2 * w, static_cast<std::uint16_t>(e.level));
                return {};
            },
            [&](const SetLoan& e) -> Result {
                if (e.slot < 0 || e.slot >= static_cast<int>(sim::kLoanSlots) || e.amount < 0 ||
                    e.amount > kMaxStartMoney || e.rate < 0 || e.rate > 1000 || e.year < 1 || e.year > 999 ||
                    e.month < 1 || e.month > 12 || e.day < 1 ||
                    e.day > static_cast<int>(
                                sim::days_in_month(static_cast<unsigned>(e.year), static_cast<unsigned>(e.month)))) {
                    return refuse(Refusal::invalid_argument,
                                  std::format("set_loan slot {} amount {} rate {} due {}-{}-{}: slot 0..4, amount "
                                              "0..{}, rate 0..1000, a calendar date in years 1..999",
                                              e.slot, e.amount, e.rate, e.year, e.month, e.day, kMaxStartMoney));
                }
                sim::Loan& l = av_.state.loan_slots[static_cast<std::size_t>(e.slot)];
                l = e.amount == 0
                        ? sim::Loan{}
                        : sim::Loan{.amount = e.amount * 4,
                                    .due = sim::pack_date(static_cast<unsigned>(e.year), static_cast<unsigned>(e.month),
                                                          static_cast<unsigned>(e.day)),
                                    .rate = static_cast<std::uint16_t>(e.rate)};
                std::int64_t sum = 0;
                for (const sim::Loan& slot : av_.state.loan_slots) {
                    sum += slot.amount;
                }
                av_.state.loans = static_cast<std::int32_t>(sum);  // five slots of at most 4 x kMaxStartMoney
                return {};
            },
            [&](const SetStammkapital& e) -> Result {
                if (e.amount < 0 || e.amount > kMaxStartMoney) {
                    return refuse(Refusal::invalid_argument,
                                  std::format("set_stammkapital {}: 0..{}", e.amount, kMaxStartMoney));
                }
                av_.state.stammkapital = e.amount * 4;
                return {};
            },
            [&](const SetEconomyIndex& e) -> Result {
                if (e.value < 5 || e.value > 220) {
                    return refuse(Refusal::invalid_argument, std::format("set_economy_index {}: 5..220", e.value));
                }
                av_.state.economy_index = static_cast<std::int16_t>(e.value);
                return {};
            },
            [&](const TerrainEdit& e) -> Result {
                const terrain::Plan p = terrain::apply(m, e);
                switch (p.outcome) {
                    case terrain::Outcome::ok:
                        return {};
                    case terrain::Outcome::invalid_argument:
                        return refuse(Refusal::invalid_argument, p.message);
                    case terrain::Outcome::occupied:
                        return refuse(Refusal::occupied, p.message);
                    case terrain::Outcome::catalogue_full:
                        return refuse(Refusal::catalogue_full, p.message);
                    case terrain::Outcome::conflict:
                        return refuse(Refusal::terrain_conflict, p.message);
                }
                return refuse(Refusal::invalid_argument, p.message);
            },
        },
        c);
}

Result Document::execute(const Command& c) {
    OA4_LOG_SCOPE("Document::execute", "cmd={} depth={}", to_string(c), depth_);
    journal_.append({.op = JournalOp::command, .label = {}, .command = c});
    const bool implicit = depth_ == 0;
    if (implicit) {
        txn_base_ = image_;
        txn_ = Step{.label = std::string{editor::name(c)}, .commands = {}, .diffs = {}};
        ++depth_;
    }
    Result r;
    try {
        r = run(c);
    } catch (...) {
        // The model may be half changed: go back to the state before the command's transaction.
        OA4_LOG_ERROR("editor.cmd", "{} threw; the transaction is rolled back", to_string(c));
        depth_ = 0;
        bulk_ = false;
        restore(txn_base_);
        throw;
    }
    if (!bulk_) {
        rebuild_derived();
        refresh_image();
    }
    if (r.ok()) {
        txn_.commands.push_back(to_string(c));
        OA4_LOG_DEBUG("editor.cmd", "{}: ok", to_string(c));
    } else {
        OA4_LOG_WARN("editor.cmd", "{} ({})", r.message, refusal_name(r.refusal));
    }
    if (implicit) {
        depth_ = 0;
        auto diffs = diff(txn_base_, image_);
        if (!diffs.empty()) {
            txn_.diffs = std::move(diffs);
            history_.push(std::move(txn_));
        }
        txn_base_ = {};
    }
    return r;
}

CommandPreview Document::try_command(const Command& c) const {
    return try_command(c, nullptr);
}

CommandPreview Document::try_command(const Command& c, tr::MapLayers* after) const {
    // Copies of the model the command may change; the city points to the copied network (sim::cmd::validate does the
    // same).
    tr::Network net = *net_;
    sim::city::City city = *city_;
    city.net = &net;
    city.rng = nullptr;
    sim::GameState state = av_.state;
    const sim::RuleOptions rules = rules_;
    CommandPreview out;
    out.result = std::visit(
        Overloaded{
            [&](const SimCommand& s) {
                return run_sim(s, {.state = &state, .rules = &rules, .net = &net, .city = &city, .controls = nullptr});
            },
            [&](const SetPortal& e) { return detail::run_transport(e, net); },
            [&](const SetTrackPiece& e) { return detail::run_transport(e, net); },
            [&](const SetStopName& e) { return detail::run_transport(e, net); },
            [&](const RepairJunctions& e) { return detail::run_transport(e, net); },
            [&](const SetVehicleName& e) {
                return detail::run_vehicle(
                    e, {.state = &state, .rules = &rules, .net = &net, .city = &city, .controls = nullptr});
            },
            [&](const SetJunctionChoice& e) { return detail::run_vehicle(e, net); },
            [&](const SetSuperProject& e) { return detail::run_super_project(e, net, state); },
            [&](const ClearSuperProject& e) { return detail::run_super_project(e, net, state); },
            [&](const SetTower& e) { return detail::run_tower(e, city); },
            [&](const RemoveTower& e) { return detail::run_tower(e, city); },
            [&](const auto& e) {
                return refuse(Refusal::invalid_argument,
                              std::format("{}: no dry run for this command", std::decay_t<decltype(e)>::kName));
            },
        },
        c);
    out.cells = changed_cells(net_->map, net.map);
    if (after != nullptr) {
        *after = std::move(net.map);
    }
    return out;
}

void Document::begin(std::string label) {
    OA4_LOG_SCOPE("Document::begin", "label={} depth={}", label, depth_);
    journal_.append({.op = JournalOp::begin, .label = label, .command = {}});
    if (depth_++ > 0) {
        return;  // joins the outer transaction
    }
    txn_base_ = image_;
    txn_ = Step{.label = std::move(label), .commands = {}, .diffs = {}};
}

void Document::begin_bulk(std::string label) {
    const bool outermost = depth_ == 0;
    begin(std::move(label));
    bulk_ = outermost;
}

bool Document::commit() {
    if (depth_ == 0) {
        OA4_LOG_WARN("editor", "commit without a transaction");
        return false;
    }
    journal_.append({.op = JournalOp::commit, .label = {}, .command = {}});
    if (--depth_ > 0) {
        return true;
    }
    OA4_LOG_SCOPE("Document::commit", "label={} commands={}", txn_.label, txn_.commands.size());
    if (bulk_) {
        bulk_ = false;
        rebuild_derived();
        refresh_image();
    }
    auto diffs = diff(txn_base_, image_);
    txn_base_ = {};
    if (diffs.empty()) {
        OA4_LOG_DEBUG("editor", "transaction '{}' changed nothing; no undo step", txn_.label);
        return true;
    }
    txn_.diffs = std::move(diffs);
    OA4_LOG_DEBUG("editor", "transaction '{}': {} commands, {} files changed, {} bytes of undo data", txn_.label,
                  txn_.commands.size(), txn_.diffs.size(), txn_.bytes());
    history_.push(std::move(txn_));
    return true;
}

bool Document::rollback() {
    if (depth_ == 0) {
        OA4_LOG_WARN("editor", "rollback without a transaction");
        return false;
    }
    OA4_LOG_SCOPE("Document::rollback", "label={} commands={}", txn_.label, txn_.commands.size());
    journal_.append({.op = JournalOp::rollback, .label = {}, .command = {}});
    depth_ = 0;
    if (txn_base_ != image_ || bulk_) {  // a bulk transaction left the image behind the model
        restore(txn_base_);
    }
    bulk_ = false;
    txn_base_ = {};
    txn_ = {};
    return true;
}

bool Document::undo() {
    if (depth_ > 0) {
        OA4_LOG_WARN("editor", "undo refused inside the transaction '{}'", txn_.label);
        return false;
    }
    const Step* step = history_.undo();
    if (step == nullptr) {
        return false;
    }
    OA4_LOG_SCOPE("Document::undo", "label={} cursor={}", step->label, history_.cursor());
    FileImage image = image_;
    if (!apply(image, step->diffs, false)) {
        (void)history_.redo();  // keep the cursor where it was
        OA4_LOG_ERROR("editor", "undo of '{}' failed: its data does not fit the current state", step->label);
        return false;
    }
    restore(image);
    journal_.append({.op = JournalOp::undo, .label = {}, .command = {}});
    OA4_LOG_DEBUG("editor", "undo '{}': hash {}", step->label, hash_);
    return true;
}

bool Document::redo() {
    if (depth_ > 0) {
        OA4_LOG_WARN("editor", "redo refused inside the transaction '{}'", txn_.label);
        return false;
    }
    const Step* step = history_.redo();
    if (step == nullptr) {
        return false;
    }
    OA4_LOG_SCOPE("Document::redo", "label={} cursor={}", step->label, history_.cursor());
    FileImage image = image_;
    if (!apply(image, step->diffs, true)) {
        (void)history_.undo();
        OA4_LOG_ERROR("editor", "redo of '{}' failed: its data does not fit the current state", step->label);
        return false;
    }
    restore(image);
    journal_.append({.op = JournalOp::redo, .label = {}, .command = {}});
    OA4_LOG_DEBUG("editor", "redo '{}': hash {}", step->label, hash_);
    return true;
}

void Document::sync_set() {
    for (std::size_t f = 0; f < save::kMapFileCount; ++f) {
        set_.file(static_cast<SaveFile>(f)) = image_[f];
    }
    // The remake-only catalogue extension (or its removal) in the sidecar; the layer files as above.
    save::store_map_layers(net_->map, set_);
    store_extra_buses(set_, image_);
    save::Sidecar& sc = set_.sidecar();
    sc.release = std::string{version_string()};
    save::Json map = map_info_;
    save::Json prov = save::Json::object();
    prov.set("origin", save::Json::string(std::string{origin_name(provenance_.origin)}));
    prov.set("base_sha256", save::Json::string(provenance_.base_sha256));
    prov.set("base_name", save::Json::string(provenance_.base_name));
    map.set("provenance", std::move(prov));
    save::Json editor = save::Json::object();
    editor.set("release", save::Json::string(std::string{version_string()}));
    map.set("editor", std::move(editor));
    sc.unknown.set("map", std::move(map));
}

std::vector<DcRepair> Document::repair_catalogue_counts(tr::MapLayers& m) {
    tr::MapLayers recount = m;
    recount.recount();
    if (m.extended()) {
        // M9.16: the counts of the unlimited catalogue are derived; nothing to report (E7 is a vanilla rule).
        m.dc = std::move(recount.dc);
        m.dcx = std::move(recount.dcx);
        return {};
    }
    std::vector<DcRepair> out;
    for (std::size_t k = 0; k < m.dc.size(); ++k) {
        if (m.dc[k] != recount.dc[k]) {
            out.push_back({.index = k, .stored = m.dc[k], .recount = recount.dc[k]});
        }
    }
    if (!out.empty()) {
        m.dc = std::move(recount.dc);
    }
    return out;
}

save::SaveSet Document::to_save_set() const {
    save::SaveSet copy = set_;
    for (std::size_t f = 0; f < save::kMapFileCount; ++f) {
        copy.file(static_cast<SaveFile>(f)) = image_[f];
    }
    save::store_map_layers(net_->map, copy);
    store_extra_buses(copy, image_);
    return copy;
}

bool Document::recompute_landclass() {
    const std::vector<std::uint16_t> before = net_->map.mr;
    for (int b = 0; b < 256; ++b) {
        sim::city::landclass_update(*city_, b);
    }
    return net_->map.mr != before;
}

save::SaveSet Document::written_set() {
    sync_set();
    save::SaveSet out = set_;
    if (edited()) {
        // E8: only the written files carry the recomputed land class; the document stays as it is.
        std::vector<std::uint16_t> keep = net_->map.mr;
        recompute_landclass();
        tr::MapLayers counted = net_->map;
        net_->map.mr = std::move(keep);
        // E7: the same for the catalogue counters of the written copy.
        (void)repair_catalogue_counts(counted);
        save::store_map_layers(counted, out);
    }
    return out;
}

std::string Document::files_hash(const save::SaveSet& set) {
    FileImage image;
    for (std::size_t f = 0; f < save::kMapFileCount; ++f) {
        image[f] = set.file(static_cast<SaveFile>(f));
    }
    const bool pieces = set.has_sidecar() && set.sidecar_opt()->unknown.find(save::kPieceLayerKey) != nullptr;
    if (save::catalogue_extension(set) || pieces) {
        tr::MapLayers m;
        if (const auto problem = save::load_map_layers(set, m, true)) {
            OA4_LOG_WARN("editor.io", "files_hash: the catalogue extension or piece layer cannot be read: {}",
                         *problem);
        }
        image[kCatalogueImageSlot] = m.extension_bytes();
        image[kPieceImageSlot] = m.piece_bytes();
    }
    if (set.has_sidecar()) {
        if (const save::Json* extra = set.sidecar_opt()->unknown.find(save::kExtraBusesKey); extra != nullptr) {
            const std::string text = extra->dump(false);
            image[kExtraBusesImageSlot].assign(text.begin(), text.end());
        }
    }
    return hash_of(image);
}

save::IoReport Document::write_copy(const std::filesystem::path& folder) {
    OA4_LOG_SCOPE("Document::write_copy", "folder={} save={}", log::path_str(folder), is_save());
    save::IoReport report;
    const save::SaveSet out = written_set();
    out.write(folder, out.is_save() ? save::WriteKind::save_folder : save::WriteKind::map_folder, report);
    if (!report.ok()) {
        OA4_LOG_ERROR("editor.io", "writing '{}' to {} failed: {}", name(), log::path_str(folder), report.summary());
    }
    return report;
}

save::IoReport Document::save(const std::filesystem::path& folder) {
    OA4_LOG_SCOPE("Document::save", "folder={} edited={}", log::path_str(folder), edited());
    std::error_code ec;
    if (!edited() && !info_dirty_ && !source_.empty() && std::filesystem::equivalent(folder, source_, ec)) {
        OA4_LOG_INFO("editor.io", "'{}' is unchanged: {} is not rewritten (E8)", name(), log::path_str(folder));
        return {};
    }
    if (edited() && recompute_landclass()) {
        refresh_image();
        OA4_LOG_INFO("editor.io", "land class recomputed (E8): hash {}", hash_);
    }
    if (net_->map.extended() && net_->map.compact_catalogue()) {
        // M9.16: back in DB.DAT's 512 rows, so the files stay in the original's format; the document adopts it.
        refresh_image();
        OA4_LOG_INFO("editor.io", "catalogue compacted into 512 rows: the map is saved in the original's format");
    }
    dc_repairs_.clear();
    if (edited()) {
        // E7 (c): stored counters that equal the recount stay; wrong ones are repaired and reported.
        dc_repairs_ = repair_catalogue_counts(net_->map);
        if (net_->map.extended()) {
            refresh_image();  // recounted silently (M9.16)
        }
        if (!dc_repairs_.empty()) {
            refresh_image();
            for (const DcRepair& r : dc_repairs_) {
                OA4_LOG_WARN("editor.io", "DC[{}] was {}, the recount gives {}: repaired on save (E7)", r.index,
                             r.stored, r.recount);
            }
            OA4_LOG_INFO("editor.io", "{} catalogue counters repaired (E7): hash {}", dc_repairs_.size(), hash_);
        }
    }
    save::IoReport report = write_copy(folder);
    if (report.ok()) {
        saved_hash_ = hash_;
        info_dirty_ = false;
        OA4_LOG_INFO("editor.io", "saved '{}' to {}: hash {}", name(), log::path_str(folder), hash_);
    }
    return report;
}

Result Document::set_unlimited_catalogue(bool on) {
    tr::MapLayers& m = net_->map;
    if (on == m.unlimited_catalogue) {
        return {};
    }
    if (depth_ > 0) {
        return refuse(
            Refusal::invalid_argument,
            std::format("unlimited catalogue {}: refused inside the transaction '{}'", on ? "on" : "off", txn_.label));
    }
    if (!on && m.extended()) {
        tr::MapLayers copy = m;
        copy.trim_rows();
        if (!copy.compact_catalogue()) {
            const unsigned used = m.used_cell_types();
            return refuse(Refusal::catalogue_full,
                          std::format("unlimited catalogue off: {} stacks are in use, the original holds {}; remove "
                                      "at least {} first",
                                      used, tr::kCellTypes - 1, used - (tr::kCellTypes - 1)));
        }
        // One undo step (not a journaled command: the journal replays commands, this is a document setting).
        const FileImage before = image_;
        m = std::move(copy);
        refresh_image();
        history_.push(
            Step{.label = "compact catalogue", .commands = {"unlimited catalogue off"}, .diffs = diff(before, image_)});
    }
    m.unlimited_catalogue = on;
    rules_.tweak.unlimited_catalogue = on;
    OA4_LOG_INFO("editor", "unlimited catalogue {} (M9.16): {} stacks in use, hash {}", on ? "on" : "off",
                 m.used_cell_types(), hash_);
    return {};
}

std::vector<std::pair<std::string, std::string>> Document::crash_info() const {
    std::vector<std::pair<std::string, std::string>> out{
        {"editor.map", name()},
        {"editor.provenance",
         std::format("{} {} {}", origin_name(provenance_.origin), provenance_.base_name, provenance_.base_sha256)},
        {"editor.hash", hash_},
        {"editor.transaction", depth_ > 0 ? txn_.label : std::string{"-"}},
        {"editor.history", std::format("{} of {} steps applied", history_.cursor(), history_.steps().size())},
    };
    const auto tail = journal_.tail(kCrashJournalLines);
    for (std::size_t i = 0; i < tail.size(); ++i) {
        out.emplace_back(std::format("editor.journal[-{}]", tail.size() - i), tail[i]);
    }
    return out;
}

}  // namespace oa4::editor
