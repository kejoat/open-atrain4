#pragma once
// The "Generate map" dialog of the editor (#415, design docs/design/random-map-generator.md 6): the parameter form of
// the random map generator (region, seed with a random button, water, hills, towns, the option check boxes, scenario
// fields), generation on a worker thread with a busy indicator, and a preview of the result (the THUMB picture,
// heights and water only) before the player accepts it. The generator itself is mapgen::generate; this class only
// collects parameters and shows the result. Accepting hands the finished document to the shell.
#include <array>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "oa4/editor/document.hpp"
#include "oa4/editor_ui/texts.hpp"
#include "oa4/mapgen/params.hpp"

struct ImTextureData;

namespace oa4::editor_ui {

class GenerateDialog {
public:
    // `tables` (the shell's) must outlive the dialog.
    explicit GenerateDialog(const editor::Tables& tables);
    GenerateDialog(const GenerateDialog&) = delete;
    GenerateDialog& operator=(const GenerateDialog&) = delete;
    GenerateDialog(GenerateDialog&&) = delete;
    GenerateDialog& operator=(GenerateDialog&&) = delete;
    ~GenerateDialog();

    // Opens the popup on the next ui() call with the form filled from `preset` (a fresh random seed when it has none).
    void open(const mapgen::Params& preset);
    void open();  // defaults, random seed

    // The form's parameters as the generator would get them; nullopt (and `error`) when the seed text is invalid.
    [[nodiscard]] std::optional<mapgen::Params> params(std::string* error = nullptr) const;
    // Starts generation on a worker thread. False when one is running or the form is invalid (the reason is logged).
    bool start();
    [[nodiscard]] bool busy() const noexcept { return future_.valid(); }
    // Blocks until the running generation is done (scripts and tests).
    void wait();
    [[nodiscard]] bool has_result() const noexcept { return result_ != nullptr; }
    [[nodiscard]] const std::string& error() const noexcept { return error_; }
    // The finished map when the form still equals what was generated; empty otherwise. Takes it.
    [[nodiscard]] std::unique_ptr<editor::Document> take();

    // Draws the popup (inside an ImGui frame) and polls the worker. Returns the accepted map ("Open this map").
    [[nodiscard]] std::unique_ptr<editor::Document> ui(Lang lang);

    // The preview picture of the current result (RGBA, mapgen::kPreviewSize square); empty without a result.
    [[nodiscard]] const std::vector<std::uint8_t>& preview() const noexcept { return preview_; }
    [[nodiscard]] bool is_open() const noexcept { return open_; }

private:
    struct Outcome {
        std::unique_ptr<editor::Document> doc;
        std::vector<std::uint8_t> preview;
        std::string error;
    };
    void poll();
    void fill(const mapgen::Params& p);
    void set_preview_texture();
    void drop_texture();
    [[nodiscard]] std::string key() const;

    const editor::Tables& tables_;
    bool open_ = false;       // the popup is (to be) shown
    bool want_open_ = false;  // opens it next frame
    bool dismiss_ = false;    // closes it next frame (the map was taken without the button)
    // Form state.
    int region_ = 1;
    int hills_ = 2;
    int town_size_ = 1;
    int city_size_ = 1;
    int difficulty_ = 1;
    int extent_ = 100;
    int water_ = 25;
    int rivers_ = 2;
    int forest_ = 10;
    int towns_ = 6;
    int slot_ = 10;
    bool empty_map_ = false;
    bool opt_towns_ = true;
    bool opt_vegetation_ = true;
    bool opt_network_ = false;
    std::array<char, 24> seed_{};
    std::array<char, 20> name_{};
    // Worker and result.
    std::future<Outcome> future_{};
    std::unique_ptr<editor::Document> result_{};
    std::vector<std::uint8_t> preview_{};
    std::string result_key_{};  // the form the result was made from
    std::string error_{};
    ImTextureData* texture_ = nullptr;
    std::vector<ImTextureData*> retired_{};
    float busy_time_ = 0.0F;
};

}  // namespace oa4::editor_ui
