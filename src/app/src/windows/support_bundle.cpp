// Mods > SUPPORT-PAKET: the support bundle from inside the game (support_bundle.hpp).
#include "oa4/app/support_bundle.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <exception>
#include <memory>
#include <string_view>
#include <vector>

#include "oa4/app/rule_page.hpp"
#include "oa4/content/edition.hpp"
#include "oa4/core/crash.hpp"
#include "oa4/core/log.hpp"
#include "oa4/mods/mod_setup.hpp"

namespace oa4::app {

namespace {

constexpr std::int32_t kMargin = 16;
constexpr std::int32_t kTop = 34;
constexpr std::int32_t kLineH = 16;
constexpr std::size_t kCols = (kSupportWindowSize.w - 2 * kMargin) / 8;
constexpr std::int32_t kButtonY = kSupportWindowSize.h - 36;
constexpr std::int32_t kIdFolder = 1001;  // button ids from 1000 (lower codes are keys)
constexpr std::int32_t kIdOk = 1002;
constexpr std::size_t kMaxLines = static_cast<std::size_t>((kButtonY - 8 - kTop) / kLineH);

struct Tr {
    std::string_view de;
    std::string_view en;
};

std::string tr(Language lang, const Tr& t) {
    return std::string{lang == Language::de ? t.de : t.en};
}

std::string game_text(std::string_view utf8) {
    std::string out = to_game_text(utf8);
    std::ranges::replace(out, '_', '-');  // the game's font draws '_' as an arrow
    return out;
}

// A path in the game's font: '/' as separator (the font has no backslash), cut into whole lines.
std::vector<std::string> path_lines(const std::filesystem::path& p) {
    std::string text = game_text(log::path_str(p));
    std::ranges::replace(text, '\\', '/');
    std::vector<std::string> out;
    for (std::size_t i = 0; i < text.size(); i += kCols) {
        out.push_back(text.substr(i, kCols));
    }
    return out;
}

std::vector<std::string> lines_of(const SupportBundleResult& r, Language L) {
    std::vector<std::string> lines;
    const auto para = [&](std::string_view text) {
        for (const std::string& l : wrap_text(game_text(text), kCols)) {
            lines.push_back(l.substr(0, kCols));
        }
    };
    if (r.folder.empty()) {
        para(tr(L, {"Das Support-Paket konnte nicht geschrieben werden:", "The support bundle could not be written:"}));
        para(r.error.empty() ? tr(L, {"unbekannter Fehler, siehe Logdatei", "unknown error, see the log file"})
                             : r.error);
        return lines;
    }
    para(tr(L, {"Das Support-Paket ist gespeichert im Ordner:", "The support bundle is saved in the folder:"}));
    for (std::string& l : path_lines(r.folder)) {
        lines.push_back(std::move(l));
    }
    lines.emplace_back();
    para(tr(L, {"Bitte den ganzen Ordner einem Fehlerbericht beilegen. Er enthaelt die Logdateien, Absturzberichte "
                "und die Liste der Mods, keine Spielstaende.",
                "Please attach the whole folder to a bug report. It holds the log files, crash reports and the list "
                "of mods, no saved games."}));
    para(tr(L, {"Dateipfade darin koennen den Benutzernamen zeigen; das Paket schreibt den Home-Ordner als Tilde. "
                "Die Logdateien nennen auch die Adresse eines Mod-Index, die auf der Online-Seite eingetragen ist. "
                "Absturzabbilder, die .dmp-Dateien, enthalten Teile des Spielspeichers.",
                "File paths in it can show your user name; the bundle writes your home folder as a tilde. The logs "
                "also name the address of a mod index set on the Online page. Crash dumps, the .dmp files, hold parts "
                "of the memory of the game."}));
    return lines;
}

}  // namespace

std::filesystem::path support_dir(const UserDirs& dirs) {
    return dirs.root / "support";
}

SupportBundleResult write_game_support_bundle(const UserDirs& dirs, const GameMods* mods, const ModChoices& choices) {
    OA4_LOG_SCOPE("write_game_support_bundle", "out={} mods_dir={}", log::path_str(support_dir(dirs)),
                  log::path_str(dirs.mods));
    SupportBundleResult r;
    try {
        // The original-file guard of the installed set, or the built-in edition database (as the CLI).
        std::unique_ptr<mods::OriginalFiles> own;
        const mods::OriginalFiles* originals = nullptr;
        if (mods != nullptr && mods->loaded() != nullptr) {
            originals = &mods->loaded()->originals();
        } else {
            own = std::make_unique<mods::OriginalFiles>(mods::OriginalFiles::from(content::EditionDb::builtin()));
            originals = own.get();
        }
        const crash::AppInfo info = mods::installed_mods_info(dirs.mods, originals, choices.enabled);
        r.folder = crash::write_support_bundle(support_dir(dirs), {}, &r.error, info);
    } catch (const std::exception& e) {
        r.folder.clear();
        r.error = e.what();
    }
    if (r.folder.empty()) {
        OA4_LOG_ERROR("app", "support bundle not written to '{}': {}", log::path_str(support_dir(dirs)), r.error);
    } else {
        OA4_LOG_INFO("app", "support bundle written to '{}'", log::path_str(r.folder));
    }
    return r;
}

ModalWindow build_support_bundle_window(const SupportBundleResult& result, Language language,
                                        const std::function<bool(const std::filesystem::path&)>& open_folder,
                                        render::Point at) {
    ModalWindow w;
    w.name = "support_bundle";
    w.save_id = kSupportWindowId;
    w.rect = {at.x, at.y, kSupportWindowSize.w, kSupportWindowSize.h};
    w.caption = game_text(tr(language, {"SUPPORT-PAKET", "SUPPORT BUNDLE"}));
    const bool can_open = !result.folder.empty() && static_cast<bool>(open_folder);
    if (can_open) {
        w.buttons.push_back({.id = kIdFolder,
                             .rect = {kMargin, kButtonY, 160, 22},
                             .label = game_text(tr(language, {"ORDNER OEFFNEN", "OPEN FOLDER"}))});
    }
    w.buttons.push_back({.id = kIdOk, .rect = {kSupportWindowSize.w - kMargin - 64, kButtonY, 64, 22}, .label = "OK"});
    std::vector<std::string> lines = lines_of(result, language);
    if (lines.size() > kMaxLines) {
        lines.resize(kMaxLines);
    }
    w.paint = [lines](ui::Canvas& c, const ui::FmtFonts& f, render::Point o) {
        for (std::size_t i = 0; i < lines.size(); ++i) {
            draw_label(c, f, {o.x + kMargin, o.y + kTop + kLineH * static_cast<std::int32_t>(i)}, lines[i]);
        }
    };
    const std::filesystem::path folder = result.folder;
    const auto open = [folder, open_folder] {
        if (!open_folder || !open_folder(folder)) {
            OA4_LOG_WARN("app", "support bundle folder '{}' could not be opened", log::path_str(folder));
        }
        return WindowAction::keep;
    };
    w.on_click = [open, can_open](std::int32_t id) {
        if (id == kIdFolder && can_open) {
            return open();
        }
        return WindowAction::close;
    };
    w.on_key = [open, can_open](std::uint16_t code) {
        const int c = code < 0x80 ? std::tolower(static_cast<int>(code)) : 0;
        if (c == 'o' && can_open) {
            return open();
        }
        return c == ' ' ? WindowAction::close : WindowAction::keep;
    };
    return w;
}

}  // namespace oa4::app
