#include "oa4/save/save_set.hpp"

#include <algorithm>
#include <cctype>
#include <format>
#include <fstream>
#include <system_error>

#include "oa4/core/log.hpp"
#include "oa4/formats/error.hpp"
#include "oa4/save/catalogue_ext.hpp"
#include "oa4/sim/clock.hpp"
#include "oa4/sim/economy.hpp"

namespace oa4::save {

namespace {

constexpr std::array<FileSpec, kFileCount> kSpecs{{
    {SaveFile::mb, "MB.DAT", 16384},
    {SaveFile::mr, "MR.DAT", 32768},
    {SaveFile::mh, "MH.DAT", 16384},
    {SaveFile::ma, "MA.DAT", 16384},
    {SaveFile::dc, "DC.DAT", 3072},
    {SaveFile::db, "DB.DAT", 8192},
    {SaveFile::dr, "DR.DAT", 12288},
    {SaveFile::ap, "AP.DAT", 700},
    {SaveFile::pb, "PB.DAT", 3450},
    {SaveFile::as, "AS.DAT", 3600},
    {SaveFile::sb, "SB.DAT", 2080},
    {SaveFile::at, "AT.DAT", 3328},
    {SaveFile::av, "AV.DAT", kAvSize},
    {SaveFile::ci, "CI.DAT", kEventTableSize},
    {SaveFile::ce, "CE.DAT", kEventTableSize},
    {SaveFile::cj, "CJ.DAT", kEventTableSize},
}};

constexpr std::size_t kStationStride = 0x3C;
constexpr std::size_t kBusStopStride = 0x34;
constexpr std::size_t kVehicleStride = 0x40;

std::string lower(std::string_view s) {
    std::string r(s);
    std::ranges::transform(r, r.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return r;
}

// DOS file names are case-insensitive; on a case-sensitive file system accept any spelling.
std::optional<std::filesystem::path> find_file(const std::filesystem::path& folder, std::string_view name) {
    std::error_code ec;
    const std::filesystem::path exact = folder / std::string(name);
    if (std::filesystem::is_regular_file(exact, ec)) {
        return exact;
    }
    const std::string wanted = lower(name);
    for (std::filesystem::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
        if (lower(it->path().filename().string()) == wanted && it->is_regular_file(ec)) {
            return it->path();
        }
    }
    return std::nullopt;
}

bool read_bytes(const std::filesystem::path& path, std::vector<std::uint8_t>& out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return false;
    }
    in.seekg(0, std::ios::end);
    const std::streamoff size = in.tellg();
    if (size < 0) {
        return false;
    }
    in.seekg(0, std::ios::beg);
    out.resize(static_cast<std::size_t>(size));
    in.read(reinterpret_cast<char*>(out.data()), size);
    return static_cast<std::streamoff>(in.gcount()) == size;
}

bool write_bytes(const std::filesystem::path& path, std::span<const std::uint8_t> data) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) {
        return false;
    }
    out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    out.flush();
    return static_cast<bool>(out);
}

std::string_view issue_name(IssueKind k) {
    switch (k) {
        case IssueKind::missing:
            return "missing";
        case IssueKind::unreadable:
            return "unreadable";
        case IssueKind::short_file:
            return "shorter than expected";
        case IssueKind::long_file:
            return "longer than expected";
        case IssueKind::bad_sidecar:
            return "malformed sidecar";
        case IssueKind::newer_sidecar:
            return "newer sidecar";
    }
    return "?";
}

}  // namespace

std::span<const FileSpec, kFileCount> file_specs() noexcept {
    return kSpecs;
}

const FileSpec& file_spec(SaveFile file) noexcept {
    return kSpecs[static_cast<std::size_t>(file)];
}

std::string IoReport::summary() const {
    if (issues.empty()) {
        return "no problems";
    }
    std::string out;
    for (const FileIssue& i : issues) {
        out += std::format("{}{}: {}", out.empty() ? "" : "; ", i.file,
                           i.message.empty() ? issue_name(i.kind) : i.message);
    }
    return out;
}

SaveSet::SaveSet(SetKind kind) : is_save_(kind != SetKind::map) {
    for (const FileSpec& spec : kSpecs) {
        file(spec.id).assign(spec.size, 0);
    }
}

void SaveSet::set_marker(std::string name, std::vector<std::uint8_t> data) {
    marker_name_ = std::move(name);
    marker_data_ = std::move(data);
}

void SaveSet::clear_marker() noexcept {
    marker_name_.reset();
    marker_data_.clear();
}

Sidecar& SaveSet::sidecar() {
    if (!sidecar_) {
        sidecar_.emplace();
    }
    return *sidecar_;
}

void SaveSet::reset_events() {
    std::ranges::fill(file(SaveFile::ci), std::uint8_t{0});
    std::ranges::fill(file(SaveFile::ce), std::uint8_t{0});
    for (std::uint8_t& b : file(SaveFile::cj)) {
        b &= 0x7F;
    }
}

SaveSet SaveSet::read(const std::filesystem::path& folder, SetKind kind, IoReport& report) {
    SaveSet set(kind == SetKind::map ? SetKind::map : SetKind::save);
    set.read_into(folder, kind, report);
    return set;
}

void SaveSet::read_into(const std::filesystem::path& folder, SetKind kind, IoReport& report) {
    OA4_LOG_SCOPE("SaveSet::read", "folder={} kind={}", folder.string(), static_cast<int>(kind));
    std::error_code ec;
    if (!std::filesystem::is_directory(folder, ec)) {
        throw formats::FormatError(
            std::format("save folder '{}' does not exist or is not a directory", folder.string()));
    }
    report = {};

    if (kind == SetKind::detect) {
        bool has_events = false;
        for (const SaveFile f : {SaveFile::ci, SaveFile::ce, SaveFile::cj}) {
            has_events = has_events || find_file(folder, file_spec(f).name).has_value();
        }
        std::string leaf = folder.filename().string();
        if (leaf.empty()) {
            leaf = folder.parent_path().filename().string();  // "SAV01/" has an empty filename
        }
        kind = (has_events || lower(leaf).starts_with("sav")) ? SetKind::save : SetKind::map;
    }
    is_save_ = kind == SetKind::save;
    reset_events();

    const std::size_t wanted = is_save_ ? kFileCount : kMapFileCount;
    for (std::size_t i = 0; i < wanted; ++i) {
        const FileSpec& spec = kSpecs[i];
        std::vector<std::uint8_t>& buffer = file(spec.id);
        const auto path = find_file(folder, spec.name);
        std::vector<std::uint8_t> data;
        if (!path) {
            report.issues.push_back({std::string(spec.name), IssueKind::missing, 0, spec.size,
                                     "missing (buffer keeps its previous content)"});
            OA4_LOG_WARN("save", "{}: file missing in '{}'", spec.name, folder.string());
            continue;
        }
        if (!read_bytes(*path, data)) {
            report.issues.push_back({std::string(spec.name), IssueKind::unreadable, 0, spec.size,
                                     std::format("cannot read '{}'", path->string())});
            OA4_LOG_ERROR("save", "{}: cannot read '{}'", spec.name, path->string());
            continue;
        }
        if (data.size() < spec.size) {
            report.issues.push_back({std::string(spec.name), IssueKind::short_file, data.size(), spec.size,
                                     std::format("{} bytes, expected {}: only the first {} bytes are overwritten",
                                                 data.size(), spec.size, data.size())});
            OA4_LOG_WARN("save", "{}: {} bytes, expected {}", spec.name, data.size(), spec.size);
        } else if (data.size() > spec.size) {
            report.issues.push_back(
                {std::string(spec.name), IssueKind::long_file, data.size(), spec.size,
                 std::format("{} bytes, expected {}: extra bytes ignored", data.size(), spec.size)});
            OA4_LOG_WARN("save", "{}: {} bytes, expected {}", spec.name, data.size(), spec.size);
        }
        std::copy_n(data.begin(), static_cast<std::ptrdiff_t>(std::min(data.size(), spec.size)), buffer.begin());
    }

    // The original reports only the last file's open/read error: AV for a map, CJ for a save.
    const std::string_view last = file_spec(is_save_ ? SaveFile::cj : SaveFile::av).name;
    report.original_failed = std::ranges::any_of(report.issues, [&](const FileIssue& i) {
        return i.file == last && (i.kind == IssueKind::missing || i.kind == IssueKind::unreadable);
    });

    clear_marker();
    for (const std::string_view marker : {"SAV", "MAP"}) {
        if (const auto path = find_file(folder, marker)) {
            std::vector<std::uint8_t> data;
            if (read_bytes(*path, data)) {
                set_marker(std::string(marker), std::move(data));
                break;
            }
        }
    }

    clear_sidecar();
    if (const auto path = find_file(folder, kSidecarFileName)) {
        std::vector<std::uint8_t> data;
        std::error_code size_error;
        // A sidecar from a foreign save is untrusted: one far beyond any real one (mod storage is at most 1 MiB per
        // mod) is not read at all.
        if (const auto size = std::filesystem::file_size(*path, size_error); !size_error && size > kMaxSidecarBytes) {
            const std::string msg = std::format("{} bytes, more than the limit of {}; ignored", size, kMaxSidecarBytes);
            report.issues.push_back({std::string(kSidecarFileName), IssueKind::bad_sidecar,
                                     static_cast<std::size_t>(std::min<std::uintmax_t>(size, SIZE_MAX)), 0, msg});
            OA4_LOG_WARN("save", "ignoring sidecar: {}", msg);
        } else if (!read_bytes(*path, data)) {
            report.issues.push_back({std::string(kSidecarFileName), IssueKind::unreadable, 0, 0, "cannot read"});
        } else {
            try {
                Sidecar s =
                    Sidecar::from_json_text(std::string_view(reinterpret_cast<const char*>(data.data()), data.size()));
                if (s.newer_than_supported()) {
                    const std::string msg = std::format(
                        "written by sidecar version {} (this release knows {}); "
                        "loaded, may not work correctly",
                        s.read_version, kSidecarVersion);
                    report.issues.push_back(
                        {std::string(kSidecarFileName), IssueKind::newer_sidecar, data.size(), 0, msg});
                    OA4_LOG_WARN("save", "{}", msg);
                }
                sidecar_ = std::move(s);
            } catch (const formats::FormatError& e) {
                report.issues.push_back(
                    {std::string(kSidecarFileName), IssueKind::bad_sidecar, data.size(), 0, e.what()});
                OA4_LOG_WARN("save", "ignoring malformed sidecar: {}", e.what());
            }
        }
    }
    // A remake-only catalogue extension or piece layer (saves.md 13, 15): AV.DAT hides the scenario number, the
    // sidecar keeps it.
    if (const unsigned scenario = sidecar_ ? hidden_scenario(*sidecar_) : 0U; scenario != 0) {
        auto& av = file(SaveFile::av);
        if (av.size() >= 2 && av[0] == 0 && av[1] == 0) {
            av[0] = static_cast<std::uint8_t>(scenario & 0xFFU);
            av[1] = static_cast<std::uint8_t>(scenario >> 8U);
            OA4_LOG_DEBUG("save", "'{}': remake-only set, scenario {} from the sidecar", folder.string(), scenario);
        }
    }
    OA4_LOG_DEBUG("save", "read '{}' as {}: {} issue(s)", folder.string(), is_save_ ? "save" : "map",
                  report.issues.size());
}

void SaveSet::write(const std::filesystem::path& folder, WriteKind kind, IoReport& report) const {
    OA4_LOG_SCOPE("SaveSet::write", "folder={} kind={} source_is_save={}", folder.string(), static_cast<int>(kind),
                  is_save_);
    report = {};
    std::error_code ec;
    std::filesystem::create_directories(folder, ec);
    if (ec) {
        report.issues.push_back(
            {folder.string(), IssueKind::unreadable, 0, 0, std::format("cannot create folder: {}", ec.message())});
        report.original_failed = true;
        OA4_LOG_ERROR("save", "cannot create '{}': {}", folder.string(), ec.message());
        return;
    }
    const bool to_save = kind == WriteKind::save_folder;
    const std::size_t count = to_save ? kFileCount : kMapFileCount;
    // Remake-only catalogue extension or piece layer (saves.md 13, 15): scenario word 0 in AV.DAT, so the original
    // lists the slot as empty and never loads it; the number goes into the sidecar's "catalogue" / "piece_layer".
    std::optional<Sidecar> sidecar = sidecar_;
    std::vector<std::uint8_t> hidden_av;
    if (sidecar && hides_scenario(*sidecar)) {
        hidden_av = file(SaveFile::av);
        if (hidden_av.size() >= 2) {
            const unsigned scenario = static_cast<unsigned>(hidden_av[0]) | (static_cast<unsigned>(hidden_av[1]) << 8U);
            hidden_av[0] = 0;
            hidden_av[1] = 0;
            for (const std::string_view key : hiding_keys()) {
                if (const Json* o = sidecar->unknown.find(key); o != nullptr && o->is_object() && scenario != 0) {
                    Json patched = *o;
                    patched.set("scenario", Json::number(scenario));
                    sidecar->unknown.set(std::string{key}, std::move(patched));
                }
            }
            sidecar->remake_only = true;
            OA4_LOG_INFO("save", "'{}': remake-only set, AV.DAT written with scenario 0 (was {})", folder.string(),
                         scenario);
        }
    }
    for (std::size_t i = 0; i < count; ++i) {
        const FileSpec& spec = kSpecs[i];
        // A map has no event files: its save is the state events_reset leaves (saves.md 10).
        std::vector<std::uint8_t> reset;
        if (to_save && !is_save_ && i >= kMapFileCount) {
            reset = file(spec.id);
            if (spec.id == SaveFile::cj) {
                for (std::uint8_t& b : reset) {
                    b &= 0x7F;
                }
            } else {
                std::ranges::fill(reset, std::uint8_t{0});
            }
        }
        const auto& data = !reset.empty()                                    ? reset
                           : (spec.id == SaveFile::av && !hidden_av.empty()) ? hidden_av
                                                                             : file(spec.id);
        if (data.size() != spec.size) {
            report.issues.push_back({std::string(spec.name), IssueKind::unreadable, data.size(), spec.size,
                                     std::format("buffer has {} bytes, expected {}", data.size(), spec.size)});
            OA4_LOG_ERROR("save", "{}: buffer has {} bytes, expected {}", spec.name, data.size(), spec.size);
            continue;
        }
        if (!write_bytes(folder / std::string(spec.name), data)) {
            report.issues.push_back({std::string(spec.name), IssueKind::unreadable, 0, spec.size,
                                     std::format("cannot write '{}'", (folder / std::string(spec.name)).string())});
            OA4_LOG_ERROR("save", "{}: cannot write in '{}'", spec.name, folder.string());
        }
    }
    // Marker: a save always has SAV; a map keeps only its MAP marker.
    std::optional<std::string> marker;
    std::span<const std::uint8_t> marker_bytes;
    if (to_save) {
        marker = "SAV";
        if (marker_name_ == "SAV") {
            marker_bytes = marker_data_;
        }
    } else if (marker_name_ == "MAP") {
        marker = marker_name_;
        marker_bytes = marker_data_;
    }
    if (marker && !write_bytes(folder / *marker, marker_bytes)) {
        report.issues.push_back({*marker, IssueKind::unreadable, 0, 0, "cannot write marker file"});
    }
    if (sidecar) {
        const std::string text = sidecar->to_json_text();
        const auto* begin = reinterpret_cast<const std::uint8_t*>(text.data());
        if (!write_bytes(folder / std::string(kSidecarFileName), std::span(begin, text.size()))) {
            report.issues.push_back(
                {std::string(kSidecarFileName), IssueKind::unreadable, 0, 0, "cannot write sidecar"});
        }
    }
    report.original_failed = !report.ok();
}

AvImage SaveSet::av() const {
    AvImage image = decode_av(file(SaveFile::av));
    // 64-bit money (#152, saves.md 14): AV.DAT holds the clamp, the sidecar the full values.
    if (sidecar_) {
        if (const Json* wide = sidecar_->unknown.find(kMoney64Key)) {
            (void)apply_money64(*wide, image.state);
        }
        // Ports and airports beyond the original's count (#363, saves.md 16): their ship and plane records.
        if (const Json* limits = sidecar_->unknown.find(kCountLimitsKey)) {
            (void)apply_count_limits(*limits, image.word(av::ports), image.word(av::airport), image.state);
        }
    }
    return image;
}

void SaveSet::set_av(const AvImage& image, AvWriteMode mode) {
    file(SaveFile::av) = encode_av(image, mode);
    Json wide = money64_to_json(image.state);
    if (wide.is_object()) {
        sidecar().unknown.set(std::string{kMoney64Key}, std::move(wide));
        OA4_LOG_DEBUG("save", "money beyond the i32 range: AV.DAT clamped, cash {} in the sidecar", image.state.cash);
    } else if (sidecar_) {
        (void)sidecar_->unknown.erase(kMoney64Key);
    }
    Json limits = count_limits_to_json(image.state);
    if (limits.is_object()) {
        sidecar().unknown.set(std::string{kCountLimitsKey}, std::move(limits));
        OA4_LOG_DEBUG("save", "{} ship / {} plane records: the further ones in the sidecar",
                      image.state.ships.records.size(), image.state.planes.records.size());
    } else if (sidecar_) {
        (void)sidecar_->unknown.erase(kCountLimitsKey);
    }
}

void SaveSet::read_network(sim::GameState& state) const {
    const auto& as = file(SaveFile::as);
    for (std::size_t i = 0; i < sim::kStationCount; ++i) {
        const std::size_t o = i * kStationStride;
        state.stations[i].active = as[o] != 0;
        state.stations[i].byte3 = as[o + 3];
        state.stations[i].word3a = static_cast<std::uint16_t>(as[o + 0x3A] | (as[o + 0x3B] << 8U));
    }
    const auto& sb = file(SaveFile::sb);
    for (std::size_t i = 0; i < sim::kBusStopCount; ++i) {
        const std::size_t o = i * kBusStopStride;
        state.bus_stops[i].active = sb[o] != 0;
        state.bus_stops[i].byte3 = sb[o + 3];
    }
    const auto& at = file(SaveFile::at);
    for (std::size_t i = 0; i < sim::kVehicleValuedSlots; ++i) {
        const std::size_t o = i * kVehicleStride;
        state.vehicle_records[i].model = at[o + 1];
        state.vehicle_records[i].b = at[o + 0x17];
    }
}

void SaveSet::write_network(const sim::GameState& state) {
    auto& as = file(SaveFile::as);
    for (std::size_t i = 0; i < sim::kStationCount; ++i) {
        const std::size_t o = i * kStationStride;
        const sim::Station& s = state.stations[i];
        if (s.active != (as[o] != 0)) {
            as[o] = s.active ? 1 : 0;
        }
        as[o + 3] = s.byte3;
        as[o + 0x3A] = static_cast<std::uint8_t>(s.word3a & 0xFFU);
        as[o + 0x3B] = static_cast<std::uint8_t>(s.word3a >> 8U);
    }
    auto& sb = file(SaveFile::sb);
    for (std::size_t i = 0; i < sim::kBusStopCount; ++i) {
        const std::size_t o = i * kBusStopStride;
        const sim::BusStop& s = state.bus_stops[i];
        if (s.active != (sb[o] != 0)) {
            sb[o] = s.active ? 1 : 0;
        }
        sb[o + 3] = s.byte3;
    }
    auto& at = file(SaveFile::at);
    for (std::size_t i = 0; i < sim::kVehicleValuedSlots; ++i) {
        const std::size_t o = i * kVehicleStride;
        at[o + 1] = state.vehicle_records[i].model;
        at[o + 0x17] = state.vehicle_records[i].b;
    }
}

bool SaveSet::read_network(sim::transport::Network& network) const {
    if (!network.load_records(file(SaveFile::at), file(SaveFile::as), file(SaveFile::sb), file(SaveFile::ap),
                              file(SaveFile::pb))) {
        return false;
    }
    // Per-stop freight settings (#200, saves.md 14a): only the sidecar has them.
    network.freight = {};
    if (sidecar_) {
        if (const Json* freight = sidecar_->unknown.find(kFreightStopsKey)) {
            (void)apply_freight_stops(*freight, network.freight);
        }
        // Buses 21..30 (#377, saves.md 14d): their records and per-bus fields.
        if (const Json* buses = sidecar_->unknown.find(kExtraBusesKey)) {
            (void)apply_extra_buses(*buses, network);
        }
    }
    return true;
}

void SaveSet::write_network(const sim::transport::Network& network) {
    const auto put = [this](SaveFile f, std::span<const std::uint8_t> bytes) {
        std::vector<std::uint8_t>& dst = file(f);
        if (dst.size() != bytes.size()) {
            OA4_LOG_ERROR("save", "{}: buffer has {} bytes, the network record table {}; not written",
                          file_spec(f).name, dst.size(), bytes.size());
            return;
        }
        std::ranges::copy(bytes, dst.begin());
    };
    put(SaveFile::at, network.at_bytes());
    put(SaveFile::as, network.stations.raw());
    put(SaveFile::sb, network.bus_stops.raw());
    put(SaveFile::ap, network.ap);
    put(SaveFile::pb, network.pb);
    Json freight = freight_stops_to_json(network.freight);
    if (freight.is_object()) {
        sidecar().unknown.set(std::string{kFreightStopsKey}, std::move(freight));
    } else if (sidecar_) {
        (void)sidecar_->unknown.erase(kFreightStopsKey);
    }
    Json buses = extra_buses_to_json(network);
    if (buses.is_object()) {
        sidecar().unknown.set(std::string{kExtraBusesKey}, std::move(buses));
    } else if (sidecar_) {
        (void)sidecar_->unknown.erase(kExtraBusesKey);
    }
}

void apply_load_rules(AvImage& image, const LoadHooks& hooks, bool vanilla_quirks, sim::World& world,
                      const sim::RuleOptions& rules) {
    OA4_LOG_SCOPE("apply_load_rules", "date={}-{:02}-{:02} {:02}:{:03} vanilla={}", image.state.year, image.state.month,
                  image.state.day, image.state.hour, image.state.sub_tick, vanilla_quirks);
    sim::GameState& s = image.state;
    sim::economy::apply_rule_limits(s, rules);
    if (vanilla_quirks) {
        // saves.md 4.4: these six bytes are saved but never restored, so the original continues without them.
        for (const ByteRange& r : av_lost_on_load_ranges()) {
            std::fill_n(image.raw.begin() + static_cast<std::ptrdiff_t>(r.offset), r.size, std::uint8_t{0});
        }
    }
    // The sub-hour tick is forced to 10,000 and the clock advanced once: next full hour, tick 0, hourly jobs skipped.
    s.sub_tick = 10000;
    sim::Events dropped;
    sim::clock::advance(s, world, dropped, rules);
    s.day_type = sim::clock::calendar_day_type(s, rules);
    s.land_row = 0;
    s.new_game_setup = false;
    s.fast_forward = false;
    s.flag_bank_closed = false;  // news flags are not saved (saves.md 10)
    s.flag_loan_surcharge = false;
    sim::economy::on_game_loaded(s, rules);
    if (rules.fix.keep_tax_on_load && s.month == 6 && s.day == 1 && s.hour == 9 && s.sub_tick == 0) {
        // A save from 1 June 08:xx lands on 09:00 and skips that hour's tax call; the fix pays it here.
        OA4_LOG_DEBUG("save", "fix.economy.keep_tax_on_load: load landed on 1 June 09:00, paying the skipped tax {}",
                      s.tax_due);
        sim::economy::tax_payment_9h(s, dropped, rules);
    }
    if (hooks.rebuild_city_blocks) {
        hooks.rebuild_city_blocks();
    }
    if (hooks.after_load) {
        hooks.after_load(s);
    }
}

}  // namespace oa4::save
