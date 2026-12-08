#include "oa4/content/identify.hpp"

#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <sstream>

#include "audio_hash.hpp"
#include "oa4/core/log.hpp"

namespace oa4::content {

namespace {

std::string_view basename(std::string_view path) {
    const std::size_t slash = path.rfind('/');
    return slash == std::string_view::npos ? path : path.substr(slash + 1);
}

// If `path` is `<root><tail>` with `root` empty or ending in '/', returns root.
std::optional<std::string> root_for(std::string_view path, std::string_view tail) {
    if (tail.empty() || !path.ends_with(tail)) {
        return std::nullopt;
    }
    const std::string_view root = path.substr(0, path.size() - tail.size());
    if (!root.empty() && root.back() != '/') {
        return std::nullopt;
    }
    return std::string{root};
}

// Hashes source files once per identification.
class HashCache {
public:
    explicit HashCache(const Source& source) : source_(source) {}
    const std::string& get(const SourceFile& f) {
        auto it = cache_.find(f.path);
        if (it == cache_.end()) {
            it = cache_.emplace(f.path, source_.sha256(f)).first;
        }
        return it->second;
    }

private:
    const Source& source_;
    std::map<std::string, std::string, std::less<>> cache_;
};

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct Candidate {
    const Edition* edition = nullptr;
    std::string root{};
    bool installed = false;
    const SourceFile* exe = nullptr;
};
// NOLINTEND(readability-redundant-member-init)

// Step 1: editions whose EXE (name, size, hash) occurs in the source.
std::vector<Candidate> find_by_exe(const Source& source, const EditionDb& db, HashCache& hashes, Identification& id) {
    std::set<std::string_view> names;
    std::set<std::uint64_t> sizes;
    for (const Edition& e : db.editions()) {
        names.insert(basename(e.exe_path));
        sizes.insert(e.exe_size);
    }
    std::vector<Candidate> found;
    for (const SourceFile& f : source.files()) {
        if (!names.contains(basename(f.path)) || !sizes.contains(f.size)) {
            continue;
        }
        const std::string& sha = hashes.get(f);
        OA4_LOG_DEBUG("content", "{}: EXE candidate '{}' size {} sha256 {}", source.name(), f.path, f.size, sha);
        if (id.exe_found.empty()) {
            id.exe_found = f.path;
            id.exe_sha256 = sha;
        }
        for (const Edition* e : db.find_by_exe(f.size, sha)) {
            Candidate c{.edition = e, .exe = &f};
            if (auto r = root_for(f.path, e->exe_path)) {
                c.root = *r;
            } else if (auto ri = root_for(f.path, std::string_view{e->exe_path}.substr(e->install_prefix.size()));
                       ri && !e->install_prefix.empty()) {
                c.root = *ri;
                c.installed = true;
            } else {
                // EXE in an unexpected folder: take its folder as the root of an installed copy.
                c.root = std::string{f.path.substr(0, f.path.size() - basename(f.path).size())};
                c.installed = !e->install_prefix.empty();
            }
            found.push_back(std::move(c));
        }
    }
    // Preferred: edition priority, then the shallowest root.
    std::ranges::stable_sort(found, [](const Candidate& a, const Candidate& b) {
        if (a.edition->priority != b.edition->priority) {
            return a.edition->priority < b.edition->priority;
        }
        return a.root.size() < b.root.size();
    });
    return found;
}

// Step 2: best match by file names and sizes (no hashing), for unknown or modified EXEs.
std::optional<Candidate> find_closest(const Source& source, const EditionDb& db) {
    std::optional<Candidate> best;
    std::size_t best_score = 0;
    for (const Edition& e : db.editions()) {
        if (e.exe_only) {
            continue;
        }
        for (const bool installed : {false, true}) {
            if (installed && e.install_prefix.empty()) {
                continue;
            }
            std::size_t score = 0;
            for (const ManifestFile& f : e.files) {
                if (installed && !f.path.starts_with(e.install_prefix)) {
                    continue;
                }
                const SourceFile* sf = source.find(installed ? f.path.substr(e.install_prefix.size()) : f.path);
                score += sf != nullptr && sf->size == f.size ? 1U : 0U;
            }
            OA4_LOG_DEBUG("content", "{}: {} ({}) matches {} of {} files by name and size", source.name(), e.id,
                          installed ? "installed" : "medium", score, e.files.size());
            // At least a tenth of the edition's files: avoids naming an edition for an unrelated folder.
            if (score > best_score && score >= 2 && score * 10 >= e.files.size()) {
                best_score = score;
                best = Candidate{.edition = &e, .installed = installed};
            }
        }
    }
    return best;
}

}  // namespace

std::string_view to_string(CheckStatus status) noexcept {
    switch (status) {
        case CheckStatus::ok:
            return "ok";
        case CheckStatus::missing:
            return "missing";
        case CheckStatus::mismatch:
            return "different";
    }
    return "?";
}

std::size_t Identification::count(CheckStatus status, bool imported_only) const noexcept {
    return static_cast<std::size_t>(std::ranges::count_if(files, [&](const FileCheck& c) {
        return c.status == status && (!imported_only || is_imported(c.file->kind));
    }));
}

bool Identification::complete() const noexcept {
    return edition != nullptr && !edition->exe_only && std::ranges::all_of(files, [](const FileCheck& c) {
               return !is_imported(c.file->kind) || c.status == CheckStatus::ok;
           });
}

std::string Identification::source_path(std::string_view manifest_path) const {
    if (!installed_layout) {
        return root + std::string{manifest_path};
    }
    if (edition != nullptr && manifest_path.starts_with(edition->install_prefix)) {
        return root + std::string{manifest_path.substr(edition->install_prefix.size())};
    }
    return {};
}

Identification identify(const Source& source, const EditionDb& db, const IdentifyOptions& options) {
    OA4_LOG_SCOPE("Identify", "source={}", source.name());
    Identification id;
    id.source = &source;
    HashCache hashes(source);

    const auto by_exe = find_by_exe(source, db, hashes, id);
    if (!by_exe.empty()) {
        const Candidate& c = by_exe.front();
        id.edition = c.edition;
        id.exe_match = true;
        id.installed_layout = c.installed;
        id.root = c.root;
        id.exe_found = c.exe->path;
        id.exe_sha256 = hashes.get(*c.exe);
        OA4_LOG_INFO("content", "{}: {} recognised by '{}' (sha256 {}), layout {}, root '{}'", source.name(),
                     id.edition->id, id.exe_found, id.exe_sha256, id.installed_layout ? "installed" : "medium",
                     id.root);
    } else if (const auto closest = find_closest(source, db)) {
        id.edition = closest->edition;
        id.installed_layout = closest->installed;
        OA4_LOG_WARN("content", "{}: no known EXE (found '{}' sha256 '{}'); closest edition by file names: {}",
                     source.name(), id.exe_found, id.exe_sha256, id.edition->id);
    } else {
        OA4_LOG_WARN("content", "{}: not recognised (no known EXE, no edition with matching files)", source.name());
        return id;
    }
    const Edition& ed = *id.edition;

    std::uint64_t total = 0;
    for (const ManifestFile& f : ed.files) {
        if (const SourceFile* sf = source.find(id.source_path(f.path)); sf != nullptr && sf->size == f.size) {
            total += f.size;
        }
    }
    std::uint64_t done = 0;
    std::set<std::string, std::less<>> mapped;
    for (const ManifestFile& f : ed.files) {
        FileCheck check{.file = &f};
        const std::string sp = id.source_path(f.path);
        const SourceFile* sf = sp.empty() ? nullptr : source.find(sp);
        if (sf != nullptr) {
            mapped.insert(sp);
            check.source_file = sf;
            if (sf->size != f.size) {
                check.status = CheckStatus::mismatch;
            } else {
                if (options.progress) {
                    options.progress("hash", f.path, done, total);
                }
                const std::string& sha = hashes.get(*sf);
                done += f.size;
                check.status = sha == f.sha256 || is_user_data(f) ? CheckStatus::ok : CheckStatus::mismatch;
                if (sha != f.sha256 && check.status == CheckStatus::ok) {
                    OA4_LOG_INFO("content", "{}: '{}' was changed by the game (user data); accepted", source.name(),
                                 sp);
                }
                if (check.status == CheckStatus::mismatch) {
                    check.actual_sha256 = sha;
                }
            }
            if (check.status == CheckStatus::mismatch) {
                OA4_LOG_WARN("content", "{}: '{}' differs: size {} (expected {}), sha256 {} (expected {})",
                             source.name(), sp, sf->size, f.size, check.actual_sha256, f.sha256);
            }
        }
        id.files.push_back(std::move(check));
    }
    for (const SourceFile& sf : source.files()) {
        if (sf.path.starts_with(id.root) && !mapped.contains(sf.path)) {
            id.unknown.push_back(sf.path);
        }
    }

    if (options.check_audio && source.disc() != nullptr) {
        const formats::DiscImage& disc = *source.disc();
        for (const AudioTrack& t : ed.audio) {
            AudioCheck ac{.track = &t};
            const formats::Track* track = disc.find_track(t.number);
            if (track != nullptr && track->is_audio()) {
                ac.actual_sectors = track->length;
                ac.actual_pcm_sha256 = detail::audio_pcm_sha256(disc, *track, options.progress);
                ac.status = ac.actual_sectors == t.sectors && ac.actual_pcm_sha256 == t.pcm_sha256
                                ? CheckStatus::ok
                                : CheckStatus::mismatch;
            }
            id.audio.push_back(std::move(ac));
        }
        for (const formats::Track& t : disc.tracks()) {
            if (t.is_audio() &&
                !std::ranges::any_of(ed.audio, [&](const AudioTrack& a) { return a.number == t.number; })) {
                id.extra_audio.push_back(t.number);
            }
        }
    }
    OA4_LOG_INFO("content", "{}: {} files ok, {} missing, {} different, {} unknown; complete={}", source.name(),
                 id.count(CheckStatus::ok), id.count(CheckStatus::missing), id.count(CheckStatus::mismatch),
                 id.unknown.size(), id.complete());
    return id;
}

std::string describe(const Identification& id, std::size_t max_list) {
    std::ostringstream os;
    const Source& src = *id.source;
    os << "source:  " << src.name() << " (" << src.type() << ", " << src.files().size() << " files";
    if (const formats::DiscImage* disc = src.disc()) {
        os << ", " << disc->tracks().size() << " tracks";
    }
    os << ")\n";
    if (id.edition == nullptr) {
        os << "edition: not recognised";
        if (!id.exe_found.empty()) {
            os << " (found " << id.exe_found << " with unknown sha256 " << id.exe_sha256 << ")";
        }
        os << "\n";
        return os.str();
    }
    const Edition& ed = *id.edition;
    os << "edition: " << ed.id << " - " << ed.name;
    if (id.exe_match) {
        os << " (recognised by " << id.exe_found << ")\n";
    } else {
        os << "\n         CLOSEST MATCH by file names only: ";
        if (id.exe_found.empty()) {
            os << "no game EXE found";
        } else {
            os << id.exe_found << " has an unknown sha256 " << id.exe_sha256 << " (modified or unknown build)";
        }
        os << "\n";
    }
    os << "layout:  "
       << (id.installed_layout ? "installed copy (contents of the medium's " + ed.install_prefix + ")"
                               : std::string{ed.is_cd() ? "CD medium" : "game folder"});
    if (!id.root.empty()) {
        os << " in sub folder " << id.root;
    }
    os << "\n";
    if (ed.exe_only) {
        os << "result:  this build is known by its EXE only; its file list has not been recorded yet, so it cannot "
              "be verified or imported\n";
        return os.str();
    }
    const auto list = [&](std::string_view title, auto&& pred, auto&& line) {
        std::vector<const FileCheck*> items;
        for (const FileCheck& c : id.files) {
            if (pred(c)) {
                items.push_back(&c);
            }
        }
        if (items.empty()) {
            return;
        }
        os << title << " (" << items.size() << "):\n";
        for (std::size_t i = 0; i < items.size() && i < max_list; ++i) {
            os << "  " << line(*items[i]) << "\n";
        }
        if (items.size() > max_list) {
            os << "  ... and " << items.size() - max_list << " more\n";
        }
    };
    os << "files:   " << id.count(CheckStatus::ok) << " ok, " << id.count(CheckStatus::missing) << " missing, "
       << id.count(CheckStatus::mismatch) << " different (of " << ed.files.size()
       << "; needed for import: " << id.count(CheckStatus::ok, true) << " ok, " << id.count(CheckStatus::missing, true)
       << " missing, " << id.count(CheckStatus::mismatch, true) << " different)\n";
    list(
        "different", [](const FileCheck& c) { return c.status == CheckStatus::mismatch; },
        [&](const FileCheck& c) {
            std::string s = c.file->path + ": ";
            if (c.source_file->size != c.file->size) {
                s += "size " + std::to_string(c.source_file->size) + ", expected " + std::to_string(c.file->size);
            } else {
                s += "sha256 " + c.actual_sha256 + ", expected " + c.file->sha256;
            }
            return s;
        });
    list(
        "missing (needed)",
        [](const FileCheck& c) { return c.status == CheckStatus::missing && is_imported(c.file->kind); },
        [](const FileCheck& c) { return c.file->path + " (" + std::string{to_string(c.file->kind)} + ")"; });
    if (const std::size_t n = id.count(CheckStatus::missing) - id.count(CheckStatus::missing, true); n > 0) {
        os << "missing (not needed, ignored): " << n << "\n";
    }
    if (!id.unknown.empty()) {
        os << "unknown files (not in the manifest, ignored): " << id.unknown.size() << ":";
        for (std::size_t i = 0; i < id.unknown.size() && i < max_list; ++i) {
            os << " " << id.unknown[i];
        }
        os << (id.unknown.size() > max_list ? " ...\n" : "\n");
    }
    if (!id.audio.empty() || !ed.audio.empty()) {
        if (src.disc() == nullptr) {
            os << "audio:   " << ed.audio.size()
               << " CD-audio tracks expected; a folder has no audio tracks (use a CD image to import the music)\n";
        } else if (id.audio.empty()) {
            os << "audio:   not checked\n";
        } else {
            std::size_t ok = 0;
            for (const AudioCheck& a : id.audio) {
                if (a.status == CheckStatus::ok) {
                    ++ok;
                } else if (a.status == CheckStatus::missing) {
                    os << "audio:   track " << a.track->number << " missing\n";
                } else {
                    os << "audio:   track " << a.track->number << " differs from the reference rip ("
                       << a.actual_sectors << " sectors, expected " << a.track->sectors << "); still imported\n";
                }
            }
            os << "audio:   " << ok << " of " << ed.audio.size() << " tracks match the reference\n";
        }
    }
    if (id.complete()) {
        os << "result:  complete, can be imported\n";
    } else if (id.installed_layout) {
        os << "result:  incomplete: an installed copy lacks the files that stay on the CD (maps, videos, music); add "
              "the CD or a CD image as another source\n";
    } else {
        os << "result:  incomplete or modified: the files listed above must be present and unchanged\n";
    }
    return os.str();
}

}  // namespace oa4::content
