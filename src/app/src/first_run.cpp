#include "oa4/app/first_run.hpp"

#include <algorithm>
#include <format>
#include <stdexcept>
#include <utility>

#include "oa4/core/log.hpp"
#include "oa4/formats/exe_layout.hpp"

namespace oa4::app {

namespace fs = std::filesystem;

namespace {

// Thrown from the progress callback to stop the importer; it reports it as a failed run, the job as cancelled.
class ImportCancelled : public std::runtime_error {
public:
    ImportCancelled() : std::runtime_error("import cancelled by the player") {}
};

std::string_view pick(Language language, std::string_view de, std::string_view en) {
    return language == Language::de ? de : en;
}

std::string edition_name(const content::EditionDb& db, std::string_view id) {
    const content::Edition* e = db.find(id);
    return e != nullptr && !e->name.empty() ? e->name : std::string{id};
}

}  // namespace

bool has_imported_data(const fs::path& data_dir) {
    std::error_code ec;
    return !data_dir.empty() && fs::is_regular_file(data_dir / content::kImportJson, ec) &&
           fs::is_directory(data_dir / "editions", ec);
}

ImportJob::ImportJob(content::ImportOptions options, content::EditionDb db)
    : options_(std::move(options)), db_(std::move(db)) {
    options_.progress = [this](std::string_view stage, std::string_view item, std::uint64_t done, std::uint64_t total) {
        if (cancel_.load()) {
            throw ImportCancelled();
        }
        const std::scoped_lock lock(mutex_);
        progress_.stage.assign(stage);
        progress_.item.assign(item);
        progress_.done = done;
        progress_.total = total;
    };
    worker_ = std::thread([this] { run(); });
}

ImportJob::~ImportJob() {
    cancel();
    if (worker_.joinable()) {
        worker_.join();
    }
}

void ImportJob::run() {
    OA4_LOG_SCOPE("ImportJob", "sources={} target={}", options_.sources.size(), options_.target.string());
    try {
        result_ = content::run_import(options_, db_);
    } catch (const std::exception& e) {  // run_import reports its own errors; this is a last resort
        OA4_LOG_ERROR("app", "import job failed: {}", e.what());
        result_.status = content::ImportStatus::failed;
        result_.message = e.what();
    }
    if (cancel_.load()) {
        OA4_LOG_INFO("app", "import cancelled by the player");
    }
    finished_.store(true);
}

ImportProgress ImportJob::progress() const {
    const std::scoped_lock lock(mutex_);
    return progress_;
}

std::string_view import_stage_text(std::string_view stage, Language language) {
    if (stage == "copy") {
        return pick(language, "Dateien werden kopiert und geprüft", "Copying and verifying files");
    }
    if (stage == "audio") {
        return pick(language, "CD-Musik wird nach FLAC umgewandelt", "Converting the CD music to FLAC");
    }
    if (stage.empty()) {
        return pick(language, "Import wird gestartet", "Starting the import");
    }
    return pick(language, "Quelle wird erkannt und geprüft", "Identifying and checking the source");
}

std::vector<std::string> importable_editions(const content::EditionDb& db) {
    std::vector<std::string> out;
    for (const content::Edition& e : db.editions()) {
        if (!e.exe_only) {
            out.push_back(std::format("{} ({})", e.name, e.id));
        }
    }
    return out;
}

ImportOutcome describe_import(const content::ImportResult& result, const content::EditionDb& db, bool cancelled,
                              Language language) {
    using content::ImportStatus;
    ImportOutcome out;
    const auto line = [&out](std::string_view text) { out.lines.emplace_back(text); };
    for (const content::SourceReport& s : result.sources) {
        out.details.push_back(s.report.empty() ? s.source : s.report);
    }
    if (!result.message.empty()) {
        out.details.push_back(std::string{to_string(result.status)} + ": " + result.message);
    }

    if (cancelled && result.status != ImportStatus::ok) {  // a cancel after the last step changes nothing
        out.headline = pick(language, "Import abgebrochen", "Import cancelled");
        line(pick(language, "Bereits geprüfte Dateien bleiben erhalten; ein neuer Import setzt dort fort.",
                  "Files that were already verified are kept; the next import continues from there."));
        return out;
    }

    switch (result.status) {
        case ImportStatus::ok: {
            out.ok = true;
            out.headline = pick(language, "Import abgeschlossen", "Import complete");
            for (const content::EditionReport& e : result.editions) {
                line(std::format("{}: {} {}, {} {}", e.name.empty() ? e.id : e.name, e.files_total,
                                 pick(language, "Dateien", "files"), e.audio.size(),
                                 pick(language, "Musikstücke (FLAC)", "music tracks (FLAC)")));
            }
            std::size_t unique = 0;
            for (const content::MapEntry& m : result.maps) {
                unique += m.duplicate_of.empty() ? 1U : 0U;
            }
            line(std::format("{}: {}", pick(language, "Karten", "Maps"), unique));
            // Issues #164, #174: only builds with known offsets drive the game; say so before the game fails to start.
            const bool playable = std::ranges::any_of(result.available, [&db](const std::string& id) {
                const content::Edition* e = db.find(id);
                return e != nullptr && formats::find_exe_layout(e->exe_size, e->exe_sha256) != nullptr;
            });
            if (!playable) {
                line(pick(language,
                          "Hinweis: Mit dieser Ausgabe allein kann OpenA4 noch nicht spielen; es braucht zusätzlich "
                          "die deutsche CD, die US-CD (C.E.O.) oder die englische Diskettenausgabe (ihr Programm "
                          "enthält die Tabellen des Spiels). Ihre Karten werden dann ebenfalls angeboten.",
                          "Note: OpenA4 cannot play with this edition alone yet; it also needs the German CD, the US "
                          "CD (C.E.O.) or the English floppy edition (their program file holds the game's tables). The "
                          "maps of this edition are then offered too."));
            }
            if (result.music.starts_with("cd-audio:")) {
                line(pick(language, "Musik: CD-Audio", "Music: CD audio"));
            } else if (result.music.starts_with("opl:")) {
                line(pick(language, "Musik: Synthesizer-Musik der Diskettenversion",
                          "Music: synthesizer music of the floppy edition"));
            }
            for (const std::string& w : result.warnings) {
                line(std::format("{}: {}", pick(language, "Hinweis", "Note"), w));
            }
            return out;
        }
        case ImportStatus::invalid_arguments:
            out.headline = pick(language, "Der Import konnte nicht starten", "The import could not start");
            line(result.message);
            return out;
        case ImportStatus::failed:
            out.headline = pick(language, "Der Import ist fehlgeschlagen", "The import failed");
            line(result.message);
            line(pick(language,
                      "Bitte freien Speicherplatz und die Lesbarkeit der Quelle prüfen; Einzelheiten stehen im Log.",
                      "Check the free disk space and that the source is readable; the log has the details."));
            return out;
        case ImportStatus::source_problem:
            break;
    }

    out.headline = pick(language, "Diese Quelle kann nicht importiert werden", "This source cannot be imported");
    bool installed_cd = false;
    for (const content::SourceReport& s : result.sources) {
        if (s.edition.empty()) {
            line(std::format("{}: {}", s.source,
                             pick(language, "keine unterstützte Ausgabe des Spiels (oder nicht lesbar)",
                                  "not a supported edition of the game (or not readable)")));
            continue;
        }
        const content::Edition* e = db.find(s.edition);
        if (e != nullptr && e->exe_only) {
            line(std::format("{}: {} - {}", s.source, edition_name(db, s.edition),
                             pick(language,
                                  "erkannt, aber ihre Dateiliste ist noch nicht erfasst; Import noch nicht "
                                  "möglich",
                                  "recognised, but its file list is not recorded yet, so it cannot be imported yet")));
            continue;
        }
        line(std::format("{}: {} ({} {}, {} {})", s.source, edition_name(db, s.edition), s.missing,
                         pick(language, "fehlen", "missing"), s.different, pick(language, "abweichend", "different")));
        installed_cd = installed_cd || (s.installed_layout && e != nullptr && e->is_cd());
    }
    if (installed_cd) {
        line(pick(language,
                  "Einem installierten Spiel fehlen die Karten, Videos und Musik der CD: bitte die CD oder ihr "
                  "Abbild als weitere Quelle hinzufügen.",
                  "An installed game lacks the maps, videos and music of the CD: add the CD or its image as another "
                  "source."));
    }
    if (result.sources.empty()) {
        line(result.message);
    }
    std::string supported;
    for (const std::string& e : importable_editions(db)) {
        supported += (supported.empty() ? "" : ", ") + e;
    }
    line(std::format("{}: {}", pick(language, "Unterstützte Ausgaben", "Supported editions"), supported));
    return out;
}

}  // namespace oa4::app
