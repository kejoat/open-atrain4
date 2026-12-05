#pragma once
// First-run import (ADR 0004, ADR 0018, docs/installer.md): when the player data folder holds no imported game, the
// game offers to import the player's own copy (CD drive, CD image, installed game folder) with the content importer
// before the title screen. This is the part without SDL or ImGui: the data-folder check, the background import job
// with progress and cancel, and the texts that explain the outcome (German and English, ADR 0012). The screen itself
// is src/app/import_screen.cpp.
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "oa4/app/texts.hpp"
#include "oa4/content/edition.hpp"
#include "oa4/content/importer.hpp"

namespace oa4::app {

// The folder holds a finished import (the importer writes import.json after a successful run).
[[nodiscard]] bool has_imported_data(const std::filesystem::path& data_dir);

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct ImportProgress {
    std::string stage{};  // importer stage: "hash" (checking the sources), "copy", "audio"; empty before the first
    std::string item{};   // file or track being worked on
    std::uint64_t done = 0;
    std::uint64_t total = 0;
};
// NOLINTEND(readability-redundant-member-init)

// Runs content::run_import on a worker thread. The progress callback is replaced by the job's own; cancel() stops the
// import at its next progress step (files already verified stay, a later run continues, docs/installer.md).
class ImportJob {
public:
    ImportJob(content::ImportOptions options, content::EditionDb db);
    ImportJob(const ImportJob&) = delete;
    ImportJob& operator=(const ImportJob&) = delete;
    ImportJob(ImportJob&&) = delete;
    ImportJob& operator=(ImportJob&&) = delete;
    ~ImportJob();  // cancels and waits for the worker

    [[nodiscard]] bool finished() const noexcept { return finished_.load(); }
    [[nodiscard]] ImportProgress progress() const;
    void cancel() noexcept { cancel_.store(true); }
    [[nodiscard]] bool cancelled() const noexcept { return cancel_.load(); }
    // Valid once finished() is true.
    [[nodiscard]] const content::ImportResult& result() const noexcept { return result_; }

private:
    void run();

    content::ImportOptions options_;
    content::EditionDb db_;
    mutable std::mutex mutex_;
    ImportProgress progress_;
    content::ImportResult result_;
    std::atomic<bool> cancel_{false};
    std::atomic<bool> finished_{false};
    std::thread worker_;  // last: started after everything it uses exists
};

// What the import screen shows for a stage ("Copying files", ...).
[[nodiscard]] std::string_view import_stage_text(std::string_view stage, Language language);

// The outcome in words: a headline and lines below it (what was imported, or what went wrong and what to do).
// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct ImportOutcome {
    bool ok = false;
    std::string headline{};
    std::vector<std::string> lines{};
    std::vector<std::string> details{};  // the importer's own report per source (technical, English)
};
// NOLINTEND(readability-redundant-member-init)
// `cancelled` (ImportJob::cancelled()) only counts when the import did not finish anyway.
[[nodiscard]] ImportOutcome describe_import(const content::ImportResult& result, const content::EditionDb& db,
                                            bool cancelled, Language language);

// The editions the importer can import (complete manifests), as "name (id)", priority order.
[[nodiscard]] std::vector<std::string> importable_editions(const content::EditionDb& db);

}  // namespace oa4::app
