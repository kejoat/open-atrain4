#include "oa4/platform/dialogs.hpp"

#include <SDL3/SDL.h>

#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "oa4/core/log.hpp"
#include "oa4/platform/window.hpp"

namespace oa4::platform {

struct FileDialog::State {
    std::mutex mutex;
    bool busy = false;
    std::optional<DialogAnswer> answer;
    // Kept alive until the callback ran: SDL reads the filters while the dialog is open.
    std::string filter_name;
    std::string patterns;
    SDL_DialogFileFilter filter{};
};

namespace {

std::string utf8(const std::filesystem::path& p) {
    const auto u8 = p.u8string();
    return {u8.begin(), u8.end()};
}

// Runs on the thread SDL chooses; `userdata` is a heap copy of the shared state pointer.
void SDLCALL on_dialog_done(void* userdata, const char* const* filelist, int /*filter*/) {
    const std::unique_ptr<std::shared_ptr<FileDialog::State>> holder(
        static_cast<std::shared_ptr<FileDialog::State>*>(userdata));
    FileDialog::State& state = **holder;
    DialogAnswer answer;
    if (filelist == nullptr) {
        answer.error = SDL_GetError();
        OA4_LOG_WARN("platform", "file dialog failed: {}", answer.error);
    } else if (filelist[0] != nullptr) {
        const std::string_view chosen{filelist[0]};
        answer.path = std::filesystem::path(std::u8string(chosen.begin(), chosen.end()));
        OA4_LOG_INFO("platform", "file dialog: chose {}", chosen);
    } else {
        OA4_LOG_DEBUG("platform", "file dialog cancelled");
    }
    const std::scoped_lock lock(state.mutex);
    state.busy = false;
    state.answer = std::move(answer);
}

}  // namespace

FileDialog::FileDialog() : state_(std::make_shared<State>()) {}

FileDialog::~FileDialog() = default;

void FileDialog::open_file(Window& parent, std::string_view filter_name, std::string_view patterns,
                           const std::filesystem::path& start) {
    {
        const std::scoped_lock lock(state_->mutex);
        if (state_->busy) {
            return;
        }
        state_->busy = true;
        state_->answer.reset();
        state_->filter_name = std::string{filter_name};
        state_->patterns = std::string{patterns};
        state_->filter = {.name = state_->filter_name.c_str(), .pattern = state_->patterns.c_str()};
    }
    const std::string location = utf8(start);
    OA4_LOG_INFO("platform", "open file dialog ({}: {}) at '{}'", filter_name, patterns, location);
    SDL_ShowOpenFileDialog(&on_dialog_done, new std::shared_ptr<State>(state_),
                           static_cast<SDL_Window*>(parent.native_handle()), &state_->filter, 1,
                           location.empty() ? nullptr : location.c_str(), false);
}

void FileDialog::open_folder(Window& parent, const std::filesystem::path& start) {
    {
        const std::scoped_lock lock(state_->mutex);
        if (state_->busy) {
            return;
        }
        state_->busy = true;
        state_->answer.reset();
    }
    const std::string location = utf8(start);
    OA4_LOG_INFO("platform", "open folder dialog at '{}'", location);
    SDL_ShowOpenFolderDialog(&on_dialog_done, new std::shared_ptr<State>(state_),
                             static_cast<SDL_Window*>(parent.native_handle()),
                             location.empty() ? nullptr : location.c_str(), false);
}

bool FileDialog::busy() const {
    const std::scoped_lock lock(state_->mutex);
    return state_->busy;
}

std::optional<DialogAnswer> FileDialog::take() {
    const std::scoped_lock lock(state_->mutex);
    return std::exchange(state_->answer, std::nullopt);
}

}  // namespace oa4::platform
