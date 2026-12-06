#pragma once
// The "Online" page of the Mods window (design docs/design/mod-index.md sections 5 and 6): the logic, no drawing.
//
// Off by default and no index URL built in (D4: no hosting). The player switches it on, enters (or pastes) the URL of
// an index.json and the publisher's minisign public key, and presses Check; the page then lists the index's mods with
// their state (new / update / installed / folder / incompatible) and installs or updates the selected one. Nothing is
// fetched without a click. Network work runs on a worker thread; poll() picks up its result once per frame, and the
// destructor cancels it.
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "oa4/app/texts.hpp"
#include "oa4/app/user_data.hpp"
#include "oa4/mods/index_client.hpp"
#include "oa4/mods/package.hpp"

namespace oa4::app {

// What the page needs from the game; the defaults are the game's own.
// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct OnlineEnv {
    std::filesystem::path mods_dir{};
    std::filesystem::path cache_dir{};       // UserDirs::mod_index_cache()
    std::filesystem::path key_state_file{};  // UserDirs::mod_index_keys(); empty = in the cache folder
    const mods::SignatureBackend* backend = mods::default_signature_backend();
    // Unix time now (tests pass a fixed clock).
    std::function<std::int64_t()> now{};
    // Transfer limits; tests allow the loopback server. `cancel` is set by the page.
    mods::HttpOptions http{};
};

struct OnlineRow {
    std::string id{};
    std::string name{};       // in the menu language, UTF-8
    std::string version{};    // offered version ("" when incompatible)
    std::string installed{};  // installed version ("" when not installed)
    mods::OfferState state = mods::OfferState::available;
};
// NOLINTEND(readability-redundant-member-init)

class OnlinePage {
public:
    enum class Field : std::uint8_t { none, url, key };

    // `installed`: the mods folder as the game scanned it (may be empty).
    OnlinePage(ModIndexSettings settings, Language language, OnlineEnv env, mods::Catalog installed);
    OnlinePage(const OnlinePage&) = delete;
    OnlinePage& operator=(const OnlinePage&) = delete;
    OnlinePage(OnlinePage&&) = delete;
    OnlinePage& operator=(OnlinePage&&) = delete;
    ~OnlinePage();  // cancels the running job and waits for it (it stops at the next chunk or step)

    [[nodiscard]] const ModIndexSettings& settings() const noexcept { return settings_; }
    [[nodiscard]] Language language() const noexcept { return language_; }

    // Switches the option on or off (off forgets the shown index; the cache stays).
    void toggle_enabled();

    // Editing the URL or the key: typed characters (printable ASCII), backspace, paste; finish() applies it.
    [[nodiscard]] Field editing() const noexcept { return editing_; }
    void edit(Field field);
    void type(char c);
    void backspace();
    void paste(std::string_view text);
    void finish_edit();
    [[nodiscard]] const std::string& edit_text() const noexcept { return edit_text_; }
    // The configured key as the window shows it: "ID <key id> <base64>" (the id is what publishers announce), or the
    // raw text when it is no minisign key.
    [[nodiscard]] std::string key_text() const;

    // Check: fetches and verifies the index on the worker. False (message() says why) when off, no URL, no usable
    // key or busy.
    bool check();
    // Install / update the selected mod (newest compatible version). False with message() when not possible.
    bool install();
    // Picks up a finished job; true when the page changed (redraw), also every 64 KiB of a running transfer.
    bool poll();
    [[nodiscard]] bool busy() const noexcept { return job_.valid(); }
    // Bytes received by the running job (shown while busy).
    [[nodiscard]] std::uint64_t progress() const noexcept { return progress_.load(); }

    [[nodiscard]] const std::vector<OnlineRow>& rows() const noexcept { return rows_; }
    [[nodiscard]] int selected() const noexcept { return selected_; }
    void select(int row);
    void select_step(int step);

    // Details of the selected mod (or the page's status when nothing is listed), wrapped, in the game's encoding.
    [[nodiscard]] std::vector<std::string> detail_lines(std::size_t columns) const;
    // Last result or refusal, UTF-8 (one line).
    [[nodiscard]] const std::string& message() const noexcept { return message_; }
    // Index name and its date, or "" when none is shown.
    [[nodiscard]] std::string index_line() const;

    // Consumed by the window: the settings changed (store openA4.json) / a package was installed (reload the mods).
    [[nodiscard]] bool take_settings_changed() noexcept { return std::exchange(settings_changed_, false); }
    [[nodiscard]] bool take_installed() noexcept { return std::exchange(installed_changed_, false); }

private:
    struct JobResult;

    [[nodiscard]] std::vector<mods::MinisignPublicKey> trusted_keys(std::string& error) const;
    [[nodiscard]] mods::IndexClientConfig client_config(mods::Fetcher* fetcher) const;
    void load_cache();
    void rebuild_rows();
    [[nodiscard]] std::string tr(std::string_view de, std::string_view en) const;

    ModIndexSettings settings_;
    Language language_;
    OnlineEnv env_;
    mods::Catalog installed_;
    std::optional<mods::VerifiedIndex> index_;
    std::vector<mods::Offer> offers_;
    std::vector<OnlineRow> rows_;
    int selected_ = -1;
    Field editing_ = Field::none;
    std::string edit_text_;
    std::string message_;
    bool settings_changed_ = false;
    bool installed_changed_ = false;
    std::future<std::shared_ptr<JobResult>> job_;
    std::shared_ptr<std::atomic<bool>> cancel_ = std::make_shared<std::atomic<bool>>(false);
    std::atomic<std::uint64_t> progress_{0};
    std::uint64_t shown_progress_ = 0;  // progress at the last redraw
};

}  // namespace oa4::app
