#include "oa4/editor/autosave.hpp"

#include <cctype>
#include <fstream>

#include "oa4/core/log.hpp"
#include "oa4/editor/document.hpp"

namespace oa4::editor {

EditorDirs editor_dirs(const std::filesystem::path& user_root) {
    const std::filesystem::path base = user_root / "editor";
    return {.maps = base / "maps", .autosave = base / "autosave"};
}

std::string folder_name(std::string_view map_name) {
    std::string out;
    for (const char ch : map_name) {
        const auto u = static_cast<unsigned char>(ch);
        if (std::isalnum(u) != 0 && u < 0x80) {
            out += static_cast<char>(std::tolower(u));
        } else if (!out.empty() && out.back() != '-') {
            out += '-';
        }
    }
    while (!out.empty() && out.back() == '-') {
        out.pop_back();
    }
    return out.empty() ? std::string{"map"} : out;
}

std::filesystem::path Autosaver::folder_for(const Document& doc) const {
    return dir_ / folder_name(doc.name());
}

bool Autosaver::save_now(Document& doc) {
    if (doc.state_hash() == last_hash_) {
        return true;  // this state is autosaved already
    }
    const std::filesystem::path folder = folder_for(doc);
    OA4_LOG_SCOPE("Autosaver::save_now", "folder={} hash={}", log::path_str(folder), doc.state_hash());
    const save::IoReport report = doc.write_copy(folder);
    if (!report.ok()) {
        OA4_LOG_WARN("editor.io", "autosave to {} failed: {}", log::path_str(folder), report.summary());
        return false;
    }
    // The journal beside the files: replaying it on its base state reproduces the autosaved state.
    const std::filesystem::path journal = folder / std::string{kJournalFileName};
    std::ofstream out(journal, std::ios::binary | std::ios::trunc);
    const std::string text = doc.journal().to_jsonl();
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    if (!out) {
        OA4_LOG_WARN("editor.io", "autosave: cannot write {}", log::path_str(journal));
        return false;
    }
    last_hash_ = doc.state_hash();
    OA4_LOG_INFO("editor.io", "autosaved '{}' to {}", doc.name(), log::path_str(folder));
    return true;
}

bool Autosaver::maybe_save(Document& doc, Clock::time_point now) {
    if (!started_) {
        started_ = true;
        last_ = now;
        return false;
    }
    // A clean document equals its saved folder; mid-transaction states are not autosaved.
    if (now - last_ < interval_ || !doc.dirty() || doc.state_hash() == last_hash_ || doc.in_transaction()) {
        return false;
    }
    last_ = now;  // a failure is retried at the next interval, not every frame
    return save_now(doc);
}

}  // namespace oa4::editor
