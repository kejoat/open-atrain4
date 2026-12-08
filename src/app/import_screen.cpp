#include "import_screen.hpp"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "oa4/app/first_run.hpp"
#include "oa4/content/drives.hpp"
#include "oa4/content/edition.hpp"
#include "oa4/core/log.hpp"
#include "oa4/core/version.hpp"
#include "oa4/formats/png.hpp"
#include "oa4/platform/dialogs.hpp"
#include "oa4/platform/events.hpp"
#include "oa4/platform/frame_pacer.hpp"
#include "oa4/platform/window.hpp"
#include "oa4/render/scaling.hpp"

namespace oa4::app {

namespace {

namespace fs = std::filesystem;

std::string utf8(const fs::path& p) {
    const auto u8 = p.u8string();
    return {u8.begin(), u8.end()};
}

fs::path from_utf8(std::string_view s) {
    return fs::path(std::u8string(s.begin(), s.end()));
}

std::string trim(std::string_view s) {
    const auto first = s.find_first_not_of(" \t\"");
    if (first == std::string_view::npos) {
        return {};
    }
    const auto last = s.find_last_not_of(" \t\"");
    return std::string{s.substr(first, last - first + 1)};
}

class ImportScreen {
public:
    ImportScreen(platform::Window& window, const ImportScreenConfig& config)
        : window_(window), config_(config), lang_(config.language) {
        refresh_drives();
    }

    ImportScreenResult run() {
        OA4_LOG_INFO("app", "first-run import screen, target {}", config_.target.string());
        platform::FramePacer pacer(30);
        const render::Rgba32Image empty{{1, 1}, {0, 0, 0, 255}};
        for (std::uint64_t frame = 0; config_.max_frames == 0 || frame < config_.max_frames; ++frame) {
            while (auto e = window_.poll_event()) {
                if (std::holds_alternative<platform::QuitEvent>(*e)) {
                    OA4_LOG_INFO("app", "import screen closed by the player");
                    return ImportScreenResult::closed;
                }
            }
            take_dialog_answer();
            if (job_ && job_->finished() && !outcome_) {
                outcome_ = describe_import(job_->result(), db_, job_->cancelled(), lang_);
                OA4_LOG_INFO("app", "import finished: {}", outcome_->headline);
            }
            window_.begin_ui_frame();
            draw();
            if (!config_.shot.empty() && config_.max_frames != 0 && frame + 1 == config_.max_frames) {
                window_.grab_next_frame([path = config_.shot](const render::Rgba32Image& img) {
                    formats::write_png_rgba(path, static_cast<std::uint32_t>(img.size.w),
                                            static_cast<std::uint32_t>(img.size.h), img.bytes);
                    OA4_LOG_INFO("app", "import screen {}x{} written to {}", img.size.w, img.size.h, path.string());
                });
            }
            window_.present(empty, {.logical = {1, 1}, .dest = {0, 0, 0, 0}, .scale = 1, .smooth = false});
            if (start_game_) {
                return ImportScreenResult::imported;
            }
            pacer.wait();
        }
        return ImportScreenResult::closed;
    }

private:
    [[nodiscard]] const char* tr(const char* de, const char* en) const { return lang_ == Language::de ? de : en; }

    void refresh_drives() { drives_ = content::optical_drives(); }

    void add_source(const fs::path& path) {
        if (path.empty()) {
            return;
        }
        if (std::ranges::find(sources_, path) == sources_.end()) {
            OA4_LOG_INFO("app", "import source added: {}", path.string());
            sources_.push_back(path);
        }
    }

    void take_dialog_answer() {
        if (auto answer = dialog_.take()) {
            if (answer->path) {
                add_source(*answer->path);
            } else if (!answer->error.empty()) {
                dialog_error_ = answer->error;
            }
        }
    }

    void start_import() {
        content::ImportOptions options{.sources = sources_, .target = config_.target};
        outcome_.reset();
        job_ = std::make_unique<ImportJob>(std::move(options), content::EditionDb::builtin());
    }

    void draw() {
        const ImGuiIO& io = ImGui::GetIO();
        ImGui::SetNextWindowPos(ImVec2(0, 0));
        ImGui::SetNextWindowSize(io.DisplaySize);
        ImGui::Begin("##import", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                         ImGuiWindowFlags_NoBringToFrontOnFocus);
        draw_header();
        ImGui::Separator();
        if (!job_) {
            draw_choose();
        } else if (!outcome_) {
            draw_running();
        } else {
            draw_outcome();
        }
        ImGui::End();
    }

    void draw_header() {
        ImGui::TextUnformatted(
            tr("OpenA4: das eigene Originalspiel importieren", "OpenA4: import your own original game"));
        ImGui::TextDisabled("%s", std::string{version_string()}.c_str());
        ImGui::SameLine(0.0F, ImGui::GetFontSize() * 2.0F);
        if (ImGui::RadioButton("Deutsch", lang_ == Language::de)) {
            switch_language(Language::de);
        }
        ImGui::SameLine();
        if (ImGui::RadioButton("English", lang_ == Language::en)) {
            switch_language(Language::en);
        }
    }

    void switch_language(Language language) {
        lang_ = language;
        if (job_ && job_->finished()) {
            outcome_ = describe_import(job_->result(), db_, job_->cancelled(), lang_);
        }
    }

    void draw_choose() {
        ImGui::TextWrapped("%s", tr("OpenA4 enthält keine Daten des Originalspiels. Importiere einmalig deine eigene "
                                    "Kopie von A IV Network$ / C.E.O. (CD oder Disketten): danach läuft das Spiel "
                                    "ohne CD und ohne Abbild. Die Quelle wird nur gelesen, nichts wird hochgeladen.",
                                    "OpenA4 contains no data of the original game. Import your own copy of A IV "
                                    "Network$ / C.E.O. (CD or floppy) once: afterwards the game runs without the CD "
                                    "or an image. The source is only read; nothing is uploaded."));
        ImGui::TextWrapped("%s", tr("Mehrere Quellen lassen sich kombinieren: die englische Diskettenversion bringt "
                                    "z. B. die Karten Como und Vancouver mit, die den CDs fehlen.",
                                    "Several sources can be combined: the English floppy release, for example, adds "
                                    "the maps Como and Vancouver, which the CDs lack."));
        ImGui::Spacing();
        ImGui::TextUnformatted(tr("Quellen", "Sources"));
        if (sources_.empty()) {
            ImGui::TextDisabled("%s", tr("(noch keine: unten eine hinzufügen)", "(none yet: add one below)"));
        }
        std::optional<std::size_t> remove;
        for (std::size_t i = 0; i < sources_.size(); ++i) {
            ImGui::PushID(static_cast<int>(i));
            if (ImGui::SmallButton(tr("Entfernen", "Remove"))) {
                remove = i;
            }
            ImGui::SameLine();
            ImGui::TextUnformatted(utf8(sources_[i]).c_str());
            ImGui::PopID();
        }
        if (remove) {
            sources_.erase(sources_.begin() + static_cast<std::ptrdiff_t>(*remove));
        }

        ImGui::Spacing();
        ImGui::SeparatorText(tr("Quelle hinzufügen", "Add a source"));
        draw_drives();
        ImGui::BeginDisabled(dialog_.busy());
        if (ImGui::Button(tr("Abbild wählen ...", "Choose an image ..."))) {
            dialog_error_.clear();
            dialog_.open_file(window_, tr("CD- und Disketten-Abbilder", "CD and floppy images"),
                              "cue;iso;mds;ccd;ima;img;vfd");
        }
        ImGui::SameLine();
        if (ImGui::Button(tr("Spielordner wählen ...", "Choose a game folder ..."))) {
            dialog_error_.clear();
            dialog_.open_folder(window_);
        }
        ImGui::EndDisabled();
        ImGui::SetNextItemWidth(std::max(200.0F, ImGui::GetContentRegionAvail().x * 0.6F));
        const bool entered = ImGui::InputTextWithHint("##path", tr("oder Pfad eingeben", "or type a path"),
                                                      path_.data(), path_.size(), ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::SameLine();
        if (ImGui::Button(tr("Hinzufügen", "Add")) || entered) {
            add_source(from_utf8(trim(path_.data())));
            path_.fill('\0');
        }
        if (!dialog_error_.empty()) {
            ImGui::TextWrapped("%s %s",
                               tr("Der Dateidialog geht nicht; bitte den Pfad eingeben:",
                                  "The file dialog is not available; type the path instead:"),
                               dialog_error_.c_str());
        }
        ImGui::Spacing();
        ImGui::TextWrapped(
            "%s",
            tr("CD-Abbilder: .cue (+ .bin), .iso, .mds (+ .mdf), .ccd (+ .img); Disketten-Abbilder: .ima, .img, .vfd "
               "(jede Diskette einzeln hinzufügen). Ein "
               "installiertes Spiel (z. B. ein DOSBox-Laufwerk C:\\INFOGRAM\\A4) braucht bei "
               "CD-Ausgaben zusätzlich die CD oder ihr Abbild (Karten, Videos, Musik). Die "
               "Musik kann noch nicht direkt vom CD-Laufwerk gelesen werden: für die Musik ein "
               "Abbild verwenden.",
               "CD images: .cue (+ .bin), .iso, .mds (+ .mdf), .ccd (+ .img); floppy images: .ima, .img, .vfd "
               "(add every disk). For a CD edition "
               "an installed game (e.g. a DOSBox drive C:\\INFOGRAM\\A4) also needs the CD or "
               "its image (maps, videos, music). The music cannot be read from a CD drive yet: "
               "use an image to get it."));
        ImGui::TextDisabled("%s %s", tr("Ziel:", "Target:"), utf8(config_.target).c_str());
        ImGui::Spacing();
        ImGui::BeginDisabled(sources_.empty());
        if (ImGui::Button(tr("Importieren", "Import"))) {
            start_import();
        }
        ImGui::EndDisabled();
    }

    void draw_drives() {
        if (drives_.empty()) {
            ImGui::TextDisabled("%s", tr("Kein CD-Laufwerk gefunden.", "No CD drive found."));
        }
        for (std::size_t i = 0; i < drives_.size(); ++i) {
            const content::OpticalDrive& d = drives_[i];
            ImGui::PushID(static_cast<int>(i) + 1000);
            ImGui::BeginDisabled(!d.has_medium);
            const std::string label = std::format("{} {} {}", tr("CD-Laufwerk", "CD drive"), utf8(d.root),
                                                  d.has_medium ? (d.label.empty() ? std::string{} : "(" + d.label + ")")
                                                               : std::string{tr("(keine CD)", "(no disc)")});
            if (ImGui::Button(label.c_str())) {
                add_source(d.root);
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::PopID();
        }
        if (ImGui::SmallButton(tr("Laufwerke neu suchen", "Look for drives again"))) {
            refresh_drives();
        }
    }

    void draw_running() {
        const ImportProgress p = job_->progress();
        ImGui::TextUnformatted(std::string{import_stage_text(p.stage, lang_)}.c_str());
        const float fraction =
            p.total == 0 ? 0.0F : static_cast<float>(static_cast<double>(p.done) / static_cast<double>(p.total));
        const std::string overlay =
            std::format("{:.0f} %  ({} / {} MB)", fraction * 100.0F, p.done >> 20U, p.total >> 20U);
        ImGui::ProgressBar(fraction, ImVec2(-1.0F, 0.0F), overlay.c_str());
        ImGui::TextDisabled("%s", p.item.c_str());
        ImGui::Spacing();
        ImGui::BeginDisabled(job_->cancelled());
        if (ImGui::Button(tr("Abbrechen", "Cancel"))) {
            job_->cancel();
        }
        ImGui::EndDisabled();
    }

    void draw_outcome() {
        const ImVec4 colour = outcome_->ok ? ImVec4(0.45F, 0.85F, 0.45F, 1.0F) : ImVec4(1.0F, 0.5F, 0.4F, 1.0F);
        ImGui::TextColored(colour, "%s", outcome_->headline.c_str());
        for (const std::string& line : outcome_->lines) {
            ImGui::TextWrapped("%s", line.c_str());
        }
        if (!outcome_->details.empty() && ImGui::CollapsingHeader(tr("Einzelheiten", "Details"))) {
            for (const std::string& d : outcome_->details) {
                ImGui::TextWrapped("%s", d.c_str());
            }
        }
        ImGui::Spacing();
        if (outcome_->ok) {
            if (ImGui::Button(tr("Spiel starten", "Start the game"))) {
                start_game_ = true;
            }
        } else if (ImGui::Button(tr("Zurück", "Back"))) {
            job_.reset();
            outcome_.reset();
        }
    }

    platform::Window& window_;
    const ImportScreenConfig& config_;
    Language lang_;
    content::EditionDb db_ = content::EditionDb::builtin();
    std::vector<fs::path> sources_;
    std::vector<content::OpticalDrive> drives_;
    std::array<char, 1024> path_{};
    platform::FileDialog dialog_;
    std::string dialog_error_;
    std::unique_ptr<ImportJob> job_;
    std::optional<ImportOutcome> outcome_;
    bool start_game_ = false;
};

}  // namespace

ImportScreenResult run_import_screen(platform::Window& window, const ImportScreenConfig& config) {
    ImportScreen screen(window, config);
    return screen.run();
}

}  // namespace oa4::app
