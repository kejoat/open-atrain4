#pragma once
// Editor folders in the per-user data folder (ADR 0012, design 5.3) and autosave: <user data>/editor/maps/<name>/ for
// the player's maps, <user data>/editor/autosave/<name>/ for the autosave copies (13 files + OPENA4.JSON + the
// journal).

#include <chrono>
#include <filesystem>
#include <string>
#include <string_view>

namespace oa4::editor {

class Document;

struct EditorDirs {
    std::filesystem::path maps;
    std::filesystem::path autosave;
};
// Paths below the user data root (oa4::app::UserDirs::root); nothing is created.
[[nodiscard]] EditorDirs editor_dirs(const std::filesystem::path& user_root);

// A folder name for a map name: letters and digits kept, everything else '-', lower case, "map" when empty.
[[nodiscard]] std::string folder_name(std::string_view map_name);

class Autosaver {
public:
    using Clock = std::chrono::steady_clock;

    explicit Autosaver(std::filesystem::path dir, std::chrono::seconds interval = std::chrono::minutes(3))
        : dir_(std::move(dir)), interval_(interval) {}

    // Writes an autosave when the document changed since the last autosave and `interval` has passed since then
    // (or since the first call). Returns true when it wrote one. Failures are logged and retried at the next interval.
    bool maybe_save(Document& doc, Clock::time_point now);
    // Writes now (unless the state is the one autosaved last). Returns false on a write failure.
    bool save_now(Document& doc);
    // The folder the document is autosaved to.
    [[nodiscard]] std::filesystem::path folder_for(const Document& doc) const;

private:
    std::filesystem::path dir_;
    std::chrono::seconds interval_;
    Clock::time_point last_{};
    bool started_ = false;
    std::string last_hash_;
};

}  // namespace oa4::editor
