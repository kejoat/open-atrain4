#include "oa4/content/importer.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <utility>

#include "audio_hash.hpp"
#include "oa4/content/flac.hpp"
#include "oa4/content/json.hpp"
#include "oa4/core/log.hpp"
#include "oa4/core/sha256.hpp"
#include "oa4/core/version.hpp"

namespace oa4::content {

namespace fs = std::filesystem;

namespace {

constexpr std::size_t kMapNameOffset = 0x20;  // AV.DAT: 16-byte space-padded map name (original/README.md)
constexpr std::size_t kMapNameSize = 16;

fs::path utf8_path(std::string_view utf8) {
    return {std::u8string(utf8.begin(), utf8.end())};
}

std::string utc_now() {
    return std::format("{:%Y-%m-%dT%H:%M:%SZ}",
                       std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now()));
}

std::string read_text_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        throw ContentError("cannot open '" + log::path_str(path) + "'");
    }
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::optional<std::string> file_sha256(const fs::path& path, std::uint64_t expected_size) {
    std::error_code ec;
    if (!fs::is_regular_file(path, ec) || fs::file_size(path, ec) != expected_size || ec) {
        return std::nullopt;
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return std::nullopt;
    }
    Sha256 h;
    std::vector<char> buf(std::size_t{1} << 20U);
    while (in) {
        in.read(buf.data(), static_cast<std::streamsize>(buf.size()));
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): bytes read as chars
        h.update(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(buf.data()),
                                               static_cast<std::size_t>(in.gcount())));
    }
    if (in.bad() || h.size() != expected_size) {
        return std::nullopt;
    }
    return to_hex(h.finish());
}

// Writes `<path>.part`, then renames it over `path` (a crash never leaves a half-written file under the real name).
class AtomicFile {
public:
    explicit AtomicFile(fs::path path) : path_(std::move(path)), part_(path_) {
        part_ += ".part";
        std::error_code ec;
        fs::create_directories(path_.parent_path(), ec);
        if (ec) {
            throw ContentError("cannot create folder '" + log::path_str(path_.parent_path()) + "': " + ec.message());
        }
        out_.open(part_, std::ios::binary | std::ios::trunc);
        if (!out_) {
            throw ContentError("cannot create '" + log::path_str(part_) + "'");
        }
    }
    AtomicFile(const AtomicFile&) = delete;
    AtomicFile& operator=(const AtomicFile&) = delete;
    AtomicFile(AtomicFile&&) = delete;
    AtomicFile& operator=(AtomicFile&&) = delete;
    ~AtomicFile() {
        if (!committed_) {
            out_.close();
            std::error_code ec;
            fs::remove(part_, ec);
        }
    }

    void write(std::span<const std::uint8_t> data) {
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): ostream writes chars
        out_.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
        if (!out_) {
            throw ContentError("writing '" + log::path_str(part_) + "' failed (disk full?)");
        }
    }
    void write(std::string_view text) {
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): bytes of the text
        write(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(text.data()), text.size()));
    }
    // Closes the part file; `verify` may check it on disk before it gets the real name.
    void commit(const std::function<void(const fs::path&)>& verify = {}) {
        out_.close();
        if (!out_) {
            throw ContentError("closing '" + log::path_str(part_) + "' failed");
        }
        if (verify) {
            verify(part_);
        }
        std::error_code ec;
        fs::rename(part_, path_, ec);
        if (ec) {
            throw ContentError("cannot rename '" + log::path_str(part_) + "' to '" + log::path_str(path_.filename()) +
                               "': " + ec.message());
        }
        committed_ = true;
    }

private:
    fs::path path_;
    fs::path part_;
    std::ofstream out_;
    bool committed_ = false;
};

void write_text_atomic(const fs::path& path, std::string_view text) {
    AtomicFile f(path);
    f.write(text);
    f.commit();
}

// ---- import record (editions/<id>/imported.tsv) ------------------------------------------------------------------

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct AudioRecord {
    int track = 0;
    std::uint32_t sectors = 0;
    std::string pcm_sha256{};
    std::uint64_t flac_bytes = 0;
    std::string flac_sha256{};
    bool reference = false;
};
// NOLINTEND(readability-redundant-member-init)

struct ImportRecord {
    std::string edition;
    bool complete = false;
    std::string imported;
    std::size_t files = 0;
    std::uint64_t bytes = 0;
    std::map<int, AudioRecord> audio;
};

std::vector<std::string_view> split_tabs(std::string_view line) {
    std::vector<std::string_view> out;
    for (std::size_t pos = 0;;) {
        const std::size_t tab = line.find('\t', pos);
        out.push_back(line.substr(pos, tab == std::string_view::npos ? std::string_view::npos : tab - pos));
        if (tab == std::string_view::npos) {
            return out;
        }
        pos = tab + 1;
    }
}

// Tolerant reader: unknown or broken lines are ignored (the record is only a cache; files are re-verified).
ImportRecord read_record(const fs::path& path) {
    ImportRecord r;
    std::error_code ec;
    if (!fs::exists(path, ec)) {
        return r;
    }
    std::istringstream in(read_text_file(path));
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        const auto f = split_tabs(line);
        try {
            if (f[0] == "edition" && f.size() == 2) {
                r.edition = f[1];
            } else if (f[0] == "status" && f.size() == 2) {
                r.complete = f[1] == "complete";
            } else if (f[0] == "imported" && f.size() == 2) {
                r.imported = f[1];
            } else if (f[0] == "files" && f.size() == 3) {
                r.files = std::stoul(std::string{f[1]});
                r.bytes = std::stoull(std::string{f[2]});
            } else if (f[0] == "audio" && f.size() == 7) {
                const AudioRecord a{.track = std::stoi(std::string{f[1]}),
                                    .sectors = static_cast<std::uint32_t>(std::stoul(std::string{f[2]})),
                                    .pcm_sha256 = std::string{f[3]},
                                    .flac_bytes = std::stoull(std::string{f[4]}),
                                    .flac_sha256 = std::string{f[5]},
                                    .reference = f[6] == "yes"};
                r.audio[a.track] = a;
            }
        } catch (const std::exception& e) {
            OA4_LOG_WARN("content", "{}: ignoring unreadable line '{}': {}", log::path_str(path), line, e.what());
        }
    }
    return r;
}

void write_record(const fs::path& path, const ImportRecord& r) {
    std::ostringstream os;
    os << "# OpenA4 import record (docs/installer.md); written by the importer, do not edit.\n"
       << "format\t1\n"
       << "edition\t" << r.edition << "\n"
       << "status\t" << (r.complete ? "complete" : "partial") << "\n"
       << "imported\t" << r.imported << "\n"
       << "generator\t" << version_string() << "\n"
       << "files\t" << r.files << "\t" << r.bytes << "\n";
    for (const auto& [track, a] : r.audio) {
        os << "audio\t" << track << "\t" << a.sectors << "\t" << a.pcm_sha256 << "\t" << a.flac_bytes << "\t"
           << a.flac_sha256 << "\t" << (a.reference ? "yes" : "no") << "\n";
    }
    write_text_atomic(path, os.str());
}

// ---- shared rules of the import and the probe ----------------------------------------------------------------------

constexpr std::size_t kNoSource = static_cast<std::size_t>(-1);

// For every file of `ed` that the importer copies: the index of the first identification that holds it verified, or
// kNoSource. The import plan and the probe both use it, so they agree on what is complete.
std::vector<std::pair<const ManifestFile*, std::size_t>> pick_sources(const Edition& ed,
                                                                      const std::vector<const Identification*>& ids) {
    std::vector<std::pair<const ManifestFile*, std::size_t>> out;
    for (const ManifestFile& f : ed.files) {
        if (!is_imported(f.kind)) {
            continue;
        }
        std::size_t from = kNoSource;
        for (std::size_t i = 0; i < ids.size() && from == kNoSource; ++i) {
            const auto it = std::ranges::find(ids[i]->files, &f, &FileCheck::file);
            if (it != ids[i]->files.end() && it->status == CheckStatus::ok) {
                from = i;
            }
        }
        out.emplace_back(&f, from);
    }
    return out;
}

// The source the CD music is read from: an image, one recognised by its EXE preferred; kNoSource if none.
std::size_t pick_audio_image(const std::vector<const Identification*>& ids) {
    std::size_t image = kNoSource;
    for (std::size_t i = 0; i < ids.size(); ++i) {
        if (ids[i]->source->disc() != nullptr &&
            (image == kNoSource || (ids[i]->exe_match && !ids[image]->exe_match))) {
            image = i;
        }
    }
    return image;
}

// "A, B, C and 3 more" (at most ten paths).
std::string list_paths(const std::vector<std::string>& paths) {
    std::string list;
    for (std::size_t i = 0; i < paths.size() && i < 10; ++i) {
        list += (i == 0 ? "" : ", ") + paths[i];
    }
    if (paths.size() > 10) {
        list += std::format(" and {} more", paths.size() - 10);
    }
    return list;
}

// ---- floppy sets ---------------------------------------------------------------------------------------------------

// The disks of a floppy edition arrive as several paths but form one source: the first floppy image path "leads"
// (it opens all disks together), the others are followers. Slot indices stay those of the caller's list.
constexpr std::size_t kNoLeader = static_cast<std::size_t>(-1);

bool is_floppy_slot(const fs::path& p) {
    return !floppy_images_of(p).empty();
}

std::size_t floppy_leader(const std::vector<fs::path>& sources) {
    const auto it = std::ranges::find_if(sources, is_floppy_slot);
    return it == sources.end() ? kNoLeader : static_cast<std::size_t>(it - sources.begin());
}

bool is_floppy_follower(const std::vector<fs::path>& sources, std::size_t leader, std::size_t index) {
    return index != leader && leader != kNoLeader && is_floppy_slot(sources[index]);
}

// All disk images of the floppy slots (an image path or a folder of images), in the caller's order.
std::vector<fs::path> floppy_disks(const std::vector<fs::path>& sources) {
    std::vector<fs::path> disks;
    for (const fs::path& p : sources) {
        const std::vector<fs::path> images = floppy_images_of(p);
        disks.insert(disks.end(), images.begin(), images.end());
    }
    return disks;
}

std::unique_ptr<Source> open_slot(const std::vector<fs::path>& sources, std::size_t leader, std::size_t index) {
    if (index != leader) {
        return open_source(sources[index]);
    }
    return open_floppy_source(floppy_disks(sources));
}

// ---- per-run state -----------------------------------------------------------------------------------------------

struct Opened {
    std::unique_ptr<Source> source;
    Identification id;
};

// Sources that identified as one edition, in the order given on the command line.
// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct EditionPlan {
    const Edition* edition = nullptr;
    std::vector<const Opened*> sources{};
    std::vector<std::pair<const ManifestFile*, const Opened*>> files{};  // needed file -> verified source
};
// NOLINTEND(readability-redundant-member-init)

class Importer {
public:
    Importer(const ImportOptions& options, const EditionDb& db) : opt_(options), db_(db) {}

    ImportResult run() {
        OA4_LOG_SCOPE("Import", "sources={} target={}", opt_.sources.size(), log::path_str(opt_.target));
        const auto start = std::chrono::steady_clock::now();
        try {
            if (check_arguments() && open_and_identify() && plan()) {
                for (EditionPlan& p : plans_) {
                    import_edition(p);
                }
                write_import_json();
            }
        } catch (const std::exception& e) {
            OA4_LOG_ERROR("content", "import failed: {}", e.what());
            fail(ImportStatus::failed, e.what());
        }
        res_.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        if (res_.status == ImportStatus::ok) {
            res_.message =
                std::format("imported {} edition(s) into {}", res_.editions.size(), log::path_str(opt_.target));
        }
        OA4_LOG_INFO("content", "import {}: {} ({:.1f} s)", to_string(res_.status), res_.message, res_.seconds);
        emit_result();
        return std::move(res_);
    }

private:
    void fail(ImportStatus status, std::string message) {
        if (res_.status == ImportStatus::ok) {
            res_.status = status;
            res_.message = std::move(message);
        }
    }

    void warn(std::string message) {
        OA4_LOG_WARN("content", "{}", message);
        event([&](JsonWriter& w) { w.key("type").value("warning").key("message").value(message); });
        res_.warnings.push_back(std::move(message));
    }

    template <class Fill>
    void event(Fill&& fill) {
        if (!opt_.event) {
            return;
        }
        JsonWriter w;
        w.begin_object().key("time").value(utc_now());
        fill(w);
        w.end_object();
        opt_.event(w.str());
    }

    void progress(std::string_view stage, std::string_view item, std::uint64_t done, std::uint64_t total) const {
        if (opt_.progress) {
            opt_.progress(stage, item, done, total);
        }
    }

    bool check_arguments() {
        if (opt_.sources.empty()) {
            fail(ImportStatus::invalid_arguments, "no source given");
            return false;
        }
        if (opt_.target.empty()) {
            fail(ImportStatus::invalid_arguments, "no target folder given");
            return false;
        }
        std::error_code ec;
        const fs::path target = fs::weakly_canonical(fs::absolute(opt_.target), ec);
        for (const fs::path& s : opt_.sources) {
            const fs::path src = fs::weakly_canonical(fs::absolute(s), ec);
            // Sources are never written: the target must not lie inside a source folder (or be the source).
            const fs::path rel = target.lexically_relative(src);
            if (fs::is_directory(src, ec) && !rel.empty() && *rel.begin() != "..") {
                fail(ImportStatus::invalid_arguments,
                     "target '" + log::path_str(opt_.target) + "' lies inside source '" + log::path_str(s) + "'");
                return false;
            }
        }
        return true;
    }

    bool open_and_identify() {
        bool ok = true;
        const std::size_t leader = floppy_leader(opt_.sources);
        for (std::size_t index = 0; index < opt_.sources.size(); ++index) {
            const fs::path& path = opt_.sources[index];
            if (is_floppy_follower(opt_.sources, leader, index)) {
                continue;  // opened together with the first floppy image
            }
            auto opened = std::make_unique<Opened>();
            SourceReport rep{.source = log::path_str(path)};
            try {
                opened->source = open_slot(opt_.sources, leader, index);
                rep.type = opened->source->type();
                const IdentifyOptions idopt{.check_audio = false, .progress = opt_.progress};
                opened->id = identify(*opened->source, db_, idopt);
            } catch (const std::exception& e) {
                rep.report = e.what();
                OA4_LOG_ERROR("content", "source {}: {}", rep.source, e.what());
                res_.sources.push_back(std::move(rep));
                fail(ImportStatus::source_problem, "cannot read source '" + log::path_str(path) + "': " + e.what());
                ok = false;
                continue;
            }
            const Identification& id = opened->id;
            rep.report = describe(id);
            if (id.edition != nullptr) {
                rep.edition = id.edition->id;
                rep.exe_match = id.exe_match;
                rep.installed_layout = id.installed_layout;
                rep.ok = id.count(CheckStatus::ok);
                rep.missing = id.count(CheckStatus::missing);
                rep.different = id.count(CheckStatus::mismatch);
            }
            event([&](JsonWriter& w) {
                w.key("type").value("source").key("source").value(rep.source).key("edition").value(rep.edition);
                w.key("exe_match").value(rep.exe_match).key("ok").value(std::uint64_t{rep.ok});
                w.key("missing").value(std::uint64_t{rep.missing}).key("different").value(std::uint64_t{rep.different});
            });
            if (id.edition == nullptr) {
                fail(ImportStatus::source_problem, "source '" + rep.source + "' is not a known edition");
                ok = false;
            } else if (id.edition->exe_only) {
                fail(ImportStatus::source_problem, "source '" + rep.source + "' is " + id.edition->id +
                                                       ", whose file list has not been recorded yet");
                ok = false;
            }
            res_.sources.push_back(std::move(rep));
            opened_.push_back(std::move(opened));
        }
        return ok;
    }

    bool plan() {
        for (const Edition& ed : db_.editions()) {
            EditionPlan p{.edition = &ed};
            for (const auto& o : opened_) {
                if (o->id.edition == &ed) {
                    p.sources.push_back(o.get());
                }
            }
            if (!p.sources.empty()) {
                plans_.push_back(std::move(p));
            }
        }
        bool ok = true;
        for (EditionPlan& p : plans_) {
            std::vector<const Identification*> ids;
            for (const Opened* o : p.sources) {
                ids.push_back(&o->id);
            }
            std::vector<std::string> problems;
            for (const auto& [f, index] : pick_sources(*p.edition, ids)) {
                if (index == kNoSource) {
                    problems.push_back(f->path);
                } else {
                    p.files.emplace_back(f, p.sources[index]);
                }
            }
            if (!problems.empty()) {
                fail(ImportStatus::source_problem,
                     std::format("edition {} is incomplete: {} needed file(s) missing or different in every source "
                                 "({})",
                                 p.edition->id, problems.size(), list_paths(problems)));
                ok = false;
            }
        }
        return ok;
    }

    fs::path edition_dir(const Edition& ed) const { return opt_.target / "editions" / ed.id; }

    void import_edition(EditionPlan& p) {
        const Edition& ed = *p.edition;
        OA4_LOG_SCOPE("ImportEdition", "edition={} files={}", ed.id, p.files.size());
        const auto start = std::chrono::steady_clock::now();
        EditionReport rep{.id = ed.id, .name = ed.name};
        for (const Opened* o : p.sources) {
            rep.sources.push_back(o->source->name());
        }
        const fs::path dir = edition_dir(ed);
        ImportRecord record = read_record(dir / "imported.tsv");
        record.edition = ed.id;
        record.complete = false;
        write_text_atomic(dir / "manifest.tsv", format_manifest(ed));
        event([&](JsonWriter& w) {
            w.key("type").value("edition_start").key("edition").value(ed.id);
            w.key("files").value(std::uint64_t{p.files.size()});
        });

        for (const auto& [f, from] : p.files) {
            rep.bytes_total += f->size;
        }
        rep.files_total = p.files.size();
        std::uint64_t done = 0;
        for (const auto& [f, from] : p.files) {
            progress("copy", f->path, done, rep.bytes_total);
            const fs::path dest = dir / "files" / utf8_path(f->path);
            const bool copied = copy_file(*f, *from, dest);
            done += f->size;
            if (copied) {
                ++rep.files_copied;
                rep.bytes_copied += f->size;
            } else {
                ++rep.files_skipped;
            }
            event([&](JsonWriter& w) {
                w.key("type").value("file").key("edition").value(ed.id).key("path").value(f->path);
                w.key("size").value(f->size).key("action").value(copied ? "copied" : "verified");
            });
        }
        progress("copy", "", rep.bytes_total, rep.bytes_total);
        record.files = rep.files_total;
        record.bytes = rep.bytes_total;

        if (ed.is_cd() && opt_.audio) {
            import_audio(p, dir, record, rep);
        }
        record.complete = true;
        record.imported = utc_now();
        write_record(dir / "imported.tsv", record);
        rep.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        OA4_LOG_INFO("content", "{}: {} files ({} copied, {} already verified), {} audio tracks, {:.1f} s", ed.id,
                     rep.files_total, rep.files_copied, rep.files_skipped, rep.audio.size(), rep.seconds);
        event([&](JsonWriter& w) {
            w.key("type").value("edition_done").key("edition").value(ed.id);
            w.key("files_copied").value(std::uint64_t{rep.files_copied});
            w.key("files_skipped").value(std::uint64_t{rep.files_skipped}).key("seconds").value(rep.seconds);
        });
        res_.editions.push_back(std::move(rep));
    }

    // Returns false if the destination already held the verified file.
    bool copy_file(const ManifestFile& f, const Opened& from, const fs::path& dest) {
        const bool user_data = is_user_data(f);  // size is checked, the content is whatever the game wrote (#304)
        if (!opt_.force && !user_data) {
            if (const auto sha = file_sha256(dest, f.size); sha && *sha == f.sha256) {
                OA4_LOG_DEBUG("content", "{}: already present and verified", f.path);
                return false;
            }
        }
        const SourceFile* sf = from.source->find(from.id.source_path(f.path));
        if (sf == nullptr) {
            throw ContentError(from.source->name() + ": '" + f.path + "' vanished since identification");
        }
        AtomicFile out(dest);
        Sha256 h;
        from.source->read(*sf, [&](std::span<const std::uint8_t> chunk) {
            h.update(chunk);
            out.write(chunk);
        });
        const std::string read_sha = to_hex(h.finish());
        if (read_sha != f.sha256 && !user_data) {
            throw ContentError(std::format("{}: '{}' changed while copying: sha256 {} (expected {})",
                                           from.source->name(), sf->path, read_sha, f.sha256));
        }
        out.commit([&](const fs::path& part) {
            // Verify what actually landed on the disk, not only what was read.
            const auto written = file_sha256(part, f.size);
            const std::string& expected = user_data ? read_sha : f.sha256;
            if (!written || *written != expected) {
                throw ContentError(std::format("verification of '{}' failed after writing: sha256 {} (expected {})",
                                               log::path_str(part), written.value_or("unreadable"), expected));
            }
        });
        OA4_LOG_DEBUG("content", "{}: copied from {} ({} bytes)", f.path, from.source->name(), f.size);
        return true;
    }

    void import_audio(const EditionPlan& p, const fs::path& dir, ImportRecord& record, EditionReport& rep) {
        std::vector<const Identification*> ids;
        for (const Opened* o : p.sources) {
            ids.push_back(&o->id);
        }
        const std::size_t index = pick_audio_image(ids);
        if (index == kNoSource) {
            // One warning for the whole run (write_import_json): another edition may bring the CD music.
            no_audio_.push_back(p.edition->id);
            OA4_LOG_DEBUG("content", "{}: no CD image among its sources, no CD music from it", p.edition->id);
            return;
        }
        const formats::DiscImage& disc = *p.sources[index]->source->disc();
        std::uint64_t total = 0;
        for (const formats::Track& t : disc.tracks()) {
            total += t.is_audio() ? std::uint64_t{t.length} * formats::kRawSectorSize : 0U;
        }
        std::uint64_t done = 0;
        for (const formats::Track& t : disc.tracks()) {
            if (!t.is_audio()) {
                continue;
            }
            rep.audio.push_back(import_track(*p.edition, disc, t, dir, record, done, total));
            done += std::uint64_t{t.length} * formats::kRawSectorSize;
            write_record(dir / "imported.tsv", record);  // resumable after every track
        }
        progress("audio", "", total, total);
    }

    AudioReport import_track(const Edition& ed, const formats::DiscImage& disc, const formats::Track& t,
                             const fs::path& dir, ImportRecord& record, std::uint64_t done, std::uint64_t total) {
        OA4_LOG_SCOPE("ImportTrack", "edition={} track={} sectors={}", ed.id, t.number, t.length);
        const fs::path dest = dir / "audio" / std::format("track{:02}.flac", t.number);
        AudioReport rep{
            .track = t.number, .sectors = t.length, .pcm_bytes = std::uint64_t{t.length} * formats::kRawSectorSize};
        const auto rec = record.audio.find(t.number);
        if (!opt_.force && rec != record.audio.end() && rec->second.sectors == t.length) {
            if (const auto sha = file_sha256(dest, rec->second.flac_bytes); sha && *sha == rec->second.flac_sha256) {
                rep.skipped = true;
                rep.flac_bytes = rec->second.flac_bytes;
                rep.matches_reference = rec->second.reference;
                OA4_LOG_DEBUG("content", "track {}: already converted and verified", t.number);
                return rep;
            }
        }
        std::vector<std::uint8_t> pcm;
        pcm.reserve(static_cast<std::size_t>(rep.pcm_bytes));
        detail::read_audio_track(
            disc, t, [&](std::span<const std::uint8_t> chunk) { pcm.insert(pcm.end(), chunk.begin(), chunk.end()); },
            [&](std::string_view what, std::string_view item, std::uint64_t d, std::uint64_t) {
                progress(what, item, done + d, total);
            });
        const std::string pcm_sha = sha256_hex(pcm);
        const std::vector<std::uint8_t> flac = encode_flac(pcm, opt_.flac_level);
        const std::string decoded_sha = sha256_hex(decode_flac(flac));
        if (decoded_sha != pcm_sha) {
            throw ContentError(std::format("track {}: FLAC round trip changed the audio (PCM sha256 {}, decoded {})",
                                           t.number, pcm_sha, decoded_sha));
        }
        const std::string flac_sha = sha256_hex(flac);
        AtomicFile out(dest);
        out.write(flac);
        out.commit([&](const fs::path& part) {
            const auto written = file_sha256(part, flac.size());
            if (!written || *written != flac_sha) {
                throw ContentError("verification of '" + log::path_str(part) + "' failed after writing");
            }
        });
        const AudioTrack* ref = nullptr;
        for (const AudioTrack& a : ed.audio) {
            ref = a.number == t.number ? &a : ref;
        }
        rep.flac_bytes = flac.size();
        rep.matches_reference = ref != nullptr && ref->sectors == t.length && ref->pcm_sha256 == pcm_sha;
        if (!rep.matches_reference) {
            warn(
                std::format("{} track {}: audio differs from the reference rip ({} sectors, sha256 {}); imported "
                            "anyway (rips of the same CD can differ in gaps and offsets)",
                            ed.id, t.number, t.length, pcm_sha));
        }
        record.audio[t.number] = AudioRecord{.track = t.number,
                                             .sectors = t.length,
                                             .pcm_sha256 = pcm_sha,
                                             .flac_bytes = flac.size(),
                                             .flac_sha256 = flac_sha,
                                             .reference = rep.matches_reference};
        OA4_LOG_INFO("content", "{} track {}: {} PCM bytes -> {} FLAC bytes ({:.1f} %), verified", ed.id, t.number,
                     rep.pcm_bytes, rep.flac_bytes,
                     rep.pcm_bytes == 0
                         ? 0.0
                         : 100.0 * static_cast<double>(rep.flac_bytes) / static_cast<double>(rep.pcm_bytes));
        event([&](JsonWriter& w) {
            w.key("type").value("audio").key("edition").value(ed.id).key("track").value(t.number);
            w.key("pcm_bytes").value(rep.pcm_bytes).key("flac_bytes").value(rep.flac_bytes);
            w.key("reference").value(rep.matches_reference);
        });
        return rep;
    }

    // ---- import.json: merged view over every complete edition in the target --------------------------------------

    struct Present {
        Edition edition;
        ImportRecord record;
        int priority = 0;
    };

    std::vector<Present> present_editions() const {
        std::vector<Present> out;
        std::error_code ec;
        const fs::path root = opt_.target / "editions";
        for (const auto& entry : fs::directory_iterator(root, ec)) {
            const fs::path& dir = entry.path();
            ImportRecord rec = read_record(dir / "imported.tsv");
            if (!rec.complete) {
                continue;
            }
            try {
                Edition ed = parse_manifest(read_text_file(dir / "manifest.tsv"), log::path_str(dir / "manifest.tsv"));
                const Edition* known = db_.find(ed.id);
                const int prio = known != nullptr ? known->priority : ed.priority;
                out.push_back({.edition = std::move(ed), .record = std::move(rec), .priority = prio});
            } catch (const std::exception& e) {
                OA4_LOG_WARN("content", "skipping {} in the summary: {}", log::path_str(dir), e.what());
            }
        }
        std::ranges::sort(out, [](const Present& a, const Present& b) {
            return a.priority != b.priority ? a.priority < b.priority : a.edition.id < b.edition.id;
        });
        return out;
    }

    static std::string map_name(const fs::path& av_dat) {
        std::ifstream in(av_dat, std::ios::binary);
        std::array<char, kMapNameOffset + kMapNameSize> head{};
        in.read(head.data(), static_cast<std::streamsize>(head.size()));
        if (in.gcount() != static_cast<std::streamsize>(head.size())) {
            return {};
        }
        std::string name;
        for (std::size_t i = kMapNameOffset; i < head.size(); ++i) {
            const auto c = static_cast<unsigned char>(head[i]);
            name.push_back(c >= 0x20 && c < 0x7F ? static_cast<char>(c) : '?');
        }
        while (!name.empty() && (name.back() == ' ' || name.back() == '?')) {
            name.pop_back();
        }
        return name;
    }

    void collect_maps(const std::vector<Present>& present) {
        std::map<std::string, std::string> first_by_key;  // layout key -> "<edition>/<folder>"
        for (const Present& pr : present) {
            std::map<std::string, std::vector<const ManifestFile*>> folders;
            for (const ManifestFile& f : pr.edition.files) {
                if (f.kind == FileKind::map) {
                    folders[f.path.substr(0, f.path.find('/'))].push_back(&f);
                }
            }
            for (const auto& [folder, files] : folders) {
                // Same 128x128 map grids (MA/MB/MH/MR.DAT) = same map, even when the name, company or
                // schedules differ (CD GOTEBORG and floppy GOTEBORG differ in AV/AS/AT.DAT only).
                Sha256 key;
                std::size_t grids = 0;
                for (const ManifestFile* f : files) {
                    const std::string_view name = std::string_view{f->path}.substr(folder.size() + 1);
                    if (name == "MA.DAT" || name == "MB.DAT" || name == "MH.DAT" || name == "MR.DAT") {
                        key.update(name);
                        key.update(f->sha256);
                        ++grids;
                    }
                }
                // Without all four grids the map is never treated as a duplicate.
                const std::string k = grids == 4 ? to_hex(key.finish()) : pr.edition.id + "/" + folder;
                MapEntry m{.edition = pr.edition.id,
                           .folder = folder,
                           .name = map_name(opt_.target / "editions" / pr.edition.id / "files" /
                                            utf8_path(folder + "/AV.DAT"))};
                if (const auto [it, inserted] = first_by_key.emplace(k, pr.edition.id + "/" + folder); !inserted) {
                    m.duplicate_of = it->second;
                }
                res_.maps.push_back(std::move(m));
            }
        }
    }

    void write_import_json() {
        const auto present = present_editions();
        for (const Present& pr : present) {
            res_.available.push_back(pr.edition.id);
        }
        if (!present.empty()) {
            res_.primary = present.front().edition.id;
            res_.music = "opl:" + present.front().edition.id;
            for (const Present& pr : present) {
                if (!pr.record.audio.empty()) {  // CD music wins over synthesizer music (ADR 0004)
                    res_.music = "cd-audio:" + pr.edition.id;
                    break;
                }
            }
            if (!no_audio_.empty() && !res_.music.starts_with("cd-audio:")) {
                std::string ids;
                for (const std::string& id : no_audio_) {
                    ids += (ids.empty() ? "" : ", ") + id;
                }
                warn(
                    std::format("{}: no CD image among the sources, so there is no CD music; add a CD image of the "
                                "game to the import (a CD drive cannot be read as audio yet)",
                                ids));
            }
        }
        collect_maps(present);

        JsonWriter w(true);
        w.begin_object();
        w.key("format").value(1).key("generator").value(version_string()).key("updated").value(utc_now());
        w.key("primary").value(res_.primary).key("music").value(res_.music);
        w.key("editions").begin_array();
        for (const Present& pr : present) {
            const Edition& ed = pr.edition;
            w.begin_object().key("id").value(ed.id).key("name").value(ed.name).key("language").value(ed.language);
            w.key("medium").value(ed.medium).key("path").value("editions/" + ed.id);
            w.key("files").value(std::uint64_t{pr.record.files}).key("bytes").value(pr.record.bytes);
            w.key("audio_tracks").value(std::uint64_t{pr.record.audio.size()});
            w.key("imported").value(pr.record.imported).end_object();
        }
        w.end_array();
        w.key("maps").begin_array();
        for (const MapEntry& m : res_.maps) {
            w.begin_object().key("edition").value(m.edition).key("folder").value(m.folder).key("name").value(m.name);
            w.key("duplicate_of");
            if (m.duplicate_of.empty()) {
                w.null();
            } else {
                w.value(m.duplicate_of);
            }
            w.end_object();
        }
        w.end_array().end_object();
        write_text_atomic(opt_.target / kImportJson, w.str() + "\n");
    }

    void emit_result() {
        if (!opt_.event) {
            return;
        }
        JsonWriter w;
        std::string available;
        for (const std::string& a : res_.available) {
            available += (available.empty() ? "" : ",") + a;
        }
        const auto maps = std::ranges::count_if(res_.maps, [](const MapEntry& m) { return m.duplicate_of.empty(); });
        w.begin_object().key("time").value(utc_now()).key("type").value("result");
        w.key("status").value(to_string(res_.status)).key("message").value(res_.message);
        w.key("available").value(available).key("primary").value(res_.primary).key("music").value(res_.music);
        w.key("maps").value(static_cast<std::uint64_t>(maps)).key("seconds").value(res_.seconds).end_object();
        opt_.event(w.str());
    }

    const ImportOptions& opt_;
    const EditionDb& db_;
    ImportResult res_;
    std::vector<std::unique_ptr<Opened>> opened_;
    std::vector<EditionPlan> plans_;
    std::vector<std::string> no_audio_;  // CD editions imported without a CD image (one warning at the end)
};

// ---- probe (the setup wizard's check page) ------------------------------------------------------------------------

class Prober {
public:
    Prober(const ImportOptions& options, const EditionDb& db) : opt_(options), db_(db) {}

    ProbeResult run() {
        OA4_LOG_SCOPE("Probe", "sources={}", opt_.sources.size());
        const auto start = std::chrono::steady_clock::now();
        if (opt_.sources.empty()) {
            res_.status = ImportStatus::invalid_arguments;
            res_.message = "no source given";
        } else {
            const std::size_t leader = floppy_leader(opt_.sources);
            for (std::size_t i = 0; i < opt_.sources.size(); ++i) {
                identify_one(i, leader);
            }
            group();
            copy_to_followers(leader);
            conclude();
        }
        res_.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        OA4_LOG_INFO("content", "probe {}: {} ({:.1f} s)", to_string(res_.status), res_.message, res_.seconds);
        event([&](JsonWriter& w) {
            w.key("type").value("result").key("status").value(to_string(res_.status));
            w.key("message").value(res_.message).key("seconds").value(res_.seconds);
        });
        return std::move(res_);
    }

private:
    template <class Fill>
    void event(Fill&& fill) const {
        if (!opt_.event) {
            return;
        }
        JsonWriter w;
        w.begin_object().key("time").value(utc_now());
        fill(w);
        w.end_object();
        opt_.event(w.str());
    }

    // The other disks of a floppy set report like the set (same edition and verdict), under their own path.
    void copy_to_followers(std::size_t leader) {
        for (std::size_t i = 0; i < res_.sources.size(); ++i) {
            if (is_floppy_follower(opt_.sources, leader, i)) {
                const std::string own = res_.sources[i].source;
                res_.sources[i] = res_.sources[leader];
                res_.sources[i].source = own;
            }
        }
    }

    void identify_one(std::size_t index, std::size_t leader) {
        const fs::path& path = opt_.sources[index];
        ProbeSource rep{.source = log::path_str(path)};
        if (is_floppy_follower(opt_.sources, leader, index)) {
            event([&](JsonWriter& w) {
                w.key("type")
                    .value("probe_start")
                    .key("index")
                    .value(std::uint64_t{index})
                    .key("source")
                    .value(rep.source);
            });
            res_.sources.push_back(std::move(rep));  // filled in by copy_to_followers()
            opened_.push_back(nullptr);
            return;
        }
        event([&](JsonWriter& w) {
            w.key("type").value("probe_start").key("index").value(std::uint64_t{index}).key("source").value(rep.source);
        });
        auto opened = std::make_unique<Opened>();
        try {
            opened->source = open_slot(opt_.sources, leader, index);
            rep.type = opened->source->type();
            if (index == leader) {
                rep.disks = floppy_disks(opt_.sources).size();
            }
            const IdentifyOptions idopt{.check_audio = false, .progress = opt_.progress};
            opened->id = identify(*opened->source, db_, idopt);
        } catch (const std::exception& e) {
            // An unreadable source is a finding here, not a failure of the probe.
            rep.error = e.what();
            OA4_LOG_WARN("content", "probe: source {}: {}", rep.source, e.what());
            res_.sources.push_back(std::move(rep));
            opened_.push_back(nullptr);
            return;
        }
        const Identification& id = opened->id;
        rep.exe_sha256 = id.exe_sha256;
        if (id.edition != nullptr) {
            rep.edition = id.edition->id;
            rep.name = id.edition->name;
            rep.language = id.edition->language;
            rep.medium = id.edition->medium;
            rep.exe_match = id.exe_match;
            rep.installed_layout = id.installed_layout;
            rep.exe_only = id.edition->exe_only;
            rep.ok = id.count(CheckStatus::ok);
            rep.missing = id.count(CheckStatus::missing);
            rep.different = id.count(CheckStatus::mismatch);
        }
        OA4_LOG_INFO("content", "probe: source {} ({}): edition '{}', exe match {}, {} ok, {} missing, {} different",
                     rep.source, rep.type, rep.edition, rep.exe_match, rep.ok, rep.missing, rep.different);
        res_.sources.push_back(std::move(rep));
        opened_.push_back(std::move(opened));
    }

    // Puts the recognised sources together per edition, with the importer's rules (pick_sources, pick_audio_image).
    void group() {
        for (const Edition& ed : db_.editions()) {
            ProbeEdition pe{.id = ed.id, .name = ed.name, .language = ed.language, .medium = ed.medium};
            std::vector<const Identification*> ids;
            for (std::size_t i = 0; i < opened_.size(); ++i) {
                if (opened_[i] != nullptr && opened_[i]->id.edition == &ed && !ed.exe_only) {
                    pe.sources.push_back(i);
                    ids.push_back(&opened_[i]->id);
                }
            }
            if (ids.empty()) {
                continue;
            }
            std::set<std::string> map_folders;
            for (const auto& [f, index] : pick_sources(ed, ids)) {
                ++pe.files;
                pe.bytes += f->size;
                if (f->kind == FileKind::map) {
                    map_folders.insert(f->path.substr(0, f->path.find('/')));
                }
                if (index == kNoSource) {
                    if (pe.missing.size() < 10) {
                        pe.missing.push_back(f->path);
                    }
                    ++pe.missing_count;
                }
            }
            pe.maps = map_folders.size();
            pe.complete = pe.missing_count == 0;
            if (ed.is_cd()) {
                const std::size_t image = pick_audio_image(ids);
                if (image == kNoSource) {
                    pe.audio_unavailable = true;
                } else {
                    const formats::DiscImage& disc = *ids[image]->source->disc();
                    pe.audio_tracks = static_cast<std::size_t>(
                        std::ranges::count_if(disc.tracks(), [](const formats::Track& t) { return t.is_audio(); }));
                    res_.sources[pe.sources[image]].audio = pe.audio_tracks > 0;
                }
            }
            for (const std::size_t i : pe.sources) {
                res_.sources[i].usable = pe.complete;
            }
            res_.editions.push_back(std::move(pe));
        }
    }

    void conclude() {
        for (std::size_t i = 0; i < res_.sources.size(); ++i) {
            const ProbeSource& s = res_.sources[i];
            event([&](JsonWriter& w) {
                w.key("type").value("probe_source").key("index").value(std::uint64_t{i}).key("source").value(s.source);
                w.key("source_type")
                    .value(s.type)
                    .key("disks")
                    .value(std::uint64_t{s.disks})
                    .key("error")
                    .value(s.error)
                    .key("edition")
                    .value(s.edition);
                w.key("name").value(s.name).key("language").value(s.language).key("medium").value(s.medium);
                w.key("exe_sha256").value(s.exe_sha256).key("exe_match").value(s.exe_match);
                w.key("installed_layout").value(s.installed_layout).key("exe_only").value(s.exe_only);
                w.key("ok").value(std::uint64_t{s.ok}).key("missing").value(std::uint64_t{s.missing});
                w.key("different").value(std::uint64_t{s.different}).key("audio").value(s.audio);
                w.key("usable").value(s.usable);
            });
        }
        std::size_t complete = 0;
        std::string problem;
        for (const ProbeEdition& e : res_.editions) {
            event([&](JsonWriter& w) {
                w.key("type").value("probe_edition").key("edition").value(e.id).key("name").value(e.name);
                w.key("language").value(e.language).key("medium").value(e.medium).key("complete").value(e.complete);
                w.key("files").value(std::uint64_t{e.files}).key("bytes").value(e.bytes);
                w.key("maps").value(std::uint64_t{e.maps}).key("audio_tracks").value(std::uint64_t{e.audio_tracks});
                w.key("audio_unavailable").value(e.audio_unavailable);
                w.key("missing")
                    .value(std::uint64_t{e.missing_count})
                    .key("missing_files")
                    .value(list_paths(e.missing));
            });
            if (e.complete) {
                ++complete;
            } else if (problem.empty()) {
                problem = std::format(
                    "edition {} is incomplete: {} needed file(s) missing or different in every "
                    "source ({})",
                    e.id, e.missing_count, list_paths(e.missing));
            }
        }
        const auto usable = std::ranges::count_if(res_.sources, [](const ProbeSource& s) { return s.usable; });
        if (complete > 0) {
            res_.message = std::format("{} of {} source(s) usable, {} edition(s) can be imported", usable,
                                       res_.sources.size(), complete);
            return;
        }
        res_.status = ImportStatus::source_problem;
        if (problem.empty()) {
            const auto known = std::ranges::find_if(res_.sources, [](const ProbeSource& s) { return s.exe_only; });
            problem = known != res_.sources.end() ? "source '" + known->source + "' is " + known->edition +
                                                        ", whose file list has not been recorded yet"
                                                  : "no source is a known edition";
        }
        res_.message = problem;
    }

    const ImportOptions& opt_;
    const EditionDb& db_;
    ProbeResult res_;
    std::vector<std::unique_ptr<Opened>> opened_;  // one per source; nullptr if it could not be read
};

}  // namespace

std::vector<std::string> ProbeResult::usable_sources() const {
    std::vector<std::string> out;
    for (const ProbeSource& s : sources) {
        if (s.usable) {
            out.push_back(s.source);
        }
    }
    return out;
}

std::string ProbeResult::to_json(bool pretty) const {
    JsonWriter w(pretty);
    w.begin_object().key("status").value(to_string(status)).key("message").value(message);
    w.key("seconds").value(seconds).key("sources").begin_array();
    for (const ProbeSource& s : sources) {
        w.begin_object().key("source").value(s.source).key("type").value(s.type).key("error").value(s.error);
        w.key("edition").value(s.edition).key("name").value(s.name).key("language").value(s.language);
        w.key("medium").value(s.medium).key("exe_sha256").value(s.exe_sha256).key("exe_match").value(s.exe_match);
        w.key("installed_layout").value(s.installed_layout).key("exe_only").value(s.exe_only);
        w.key("ok").value(std::uint64_t{s.ok}).key("missing").value(std::uint64_t{s.missing});
        w.key("different").value(std::uint64_t{s.different}).key("audio").value(s.audio);
        w.key("usable").value(s.usable).end_object();
    }
    w.end_array().key("editions").begin_array();
    for (const ProbeEdition& e : editions) {
        w.begin_object().key("id").value(e.id).key("name").value(e.name).key("language").value(e.language);
        w.key("medium").value(e.medium).key("sources").begin_array();
        for (const std::size_t i : e.sources) {
            w.value(std::uint64_t{i});
        }
        w.end_array().key("complete").value(e.complete).key("files").value(std::uint64_t{e.files});
        w.key("bytes").value(e.bytes).key("maps").value(std::uint64_t{e.maps});
        w.key("audio_tracks").value(std::uint64_t{e.audio_tracks}).key("audio_unavailable").value(e.audio_unavailable);
        w.key("missing_count").value(std::uint64_t{e.missing_count}).key("missing").begin_array();
        for (const std::string& m : e.missing) {
            w.value(m);
        }
        w.end_array().end_object();
    }
    w.end_array().end_object();
    return w.str();
}

ProbeResult probe_sources(const ImportOptions& options, const EditionDb& db) {
    return Prober(options, db).run();
}

std::string_view to_string(ImportStatus status) noexcept {
    switch (status) {
        case ImportStatus::ok:
            return "ok";
        case ImportStatus::invalid_arguments:
            return "invalid-arguments";
        case ImportStatus::source_problem:
            return "source-problem";
        case ImportStatus::failed:
            return "failed";
    }
    return "?";
}

std::string ImportResult::to_json(bool pretty) const {
    JsonWriter w(pretty);
    w.begin_object().key("status").value(to_string(status)).key("message").value(message);
    w.key("seconds").value(seconds);
    w.key("sources").begin_array();
    for (const SourceReport& s : sources) {
        w.begin_object().key("source").value(s.source).key("type").value(s.type).key("edition").value(s.edition);
        w.key("exe_match").value(s.exe_match).key("installed_layout").value(s.installed_layout);
        w.key("ok").value(std::uint64_t{s.ok}).key("missing").value(std::uint64_t{s.missing});
        w.key("different").value(std::uint64_t{s.different}).key("report").value(s.report).end_object();
    }
    w.end_array().key("editions").begin_array();
    for (const EditionReport& e : editions) {
        w.begin_object().key("id").value(e.id).key("name").value(e.name).key("sources").begin_array();
        for (const std::string& s : e.sources) {
            w.value(s);
        }
        w.end_array();
        w.key("files_total")
            .value(std::uint64_t{e.files_total})
            .key("files_copied")
            .value(std::uint64_t{e.files_copied});
        w.key("files_skipped").value(std::uint64_t{e.files_skipped}).key("bytes_total").value(e.bytes_total);
        w.key("bytes_copied").value(e.bytes_copied).key("seconds").value(e.seconds).key("audio").begin_array();
        for (const AudioReport& a : e.audio) {
            w.begin_object().key("track").value(a.track).key("sectors").value(std::uint64_t{a.sectors});
            w.key("pcm_bytes").value(a.pcm_bytes).key("flac_bytes").value(a.flac_bytes).key("skipped").value(a.skipped);
            w.key("reference").value(a.matches_reference).end_object();
        }
        w.end_array().end_object();
    }
    w.end_array().key("available").begin_array();
    for (const std::string& a : available) {
        w.value(a);
    }
    w.end_array().key("primary").value(primary).key("music").value(music).key("maps").begin_array();
    for (const MapEntry& m : maps) {
        w.begin_object().key("edition").value(m.edition).key("folder").value(m.folder).key("name").value(m.name);
        w.key("duplicate_of").value(m.duplicate_of).end_object();
    }
    w.end_array().key("warnings").begin_array();
    for (const std::string& s : warnings) {
        w.value(s);
    }
    w.end_array().end_object();
    return w.str();
}

ImportResult run_import(const ImportOptions& options, const EditionDb& db) {
    return Importer(options, db).run();
}

}  // namespace oa4::content
