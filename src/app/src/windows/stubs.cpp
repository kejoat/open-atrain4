// Placeholder windows of the registry (registry.hpp): what a window does until its package implements it.
#include <format>
#include <memory>
#include <string>

#include "oa4/app/windows/registry.hpp"
#include "oa4/core/log.hpp"

namespace oa4::app {
namespace {

class StubWindow final : public GameWindow {
public:
    explicit StubWindow(const WindowEntry& entry) : entry_(&entry) {}
    Step open(WindowContext& ctx) override {
        OA4_LOG_WARN("app", "window '{}' ({}, A4.FMT {}) is not implemented yet (package {})", entry_->name,
                     entry_->title, entry_->fmt_id, entry_->package);
        ctx.own_message(
            std::format("{}: {}", to_game_text(entry_->title), text(Text::not_implemented, ctx.language())));
        return Step::close;
    }

private:
    const WindowEntry* entry_;
};

class LegacyHandOver final : public GameWindow {
public:
    LegacyHandOver(const WindowEntry& entry, LegacyWindow legacy) : entry_(&entry), legacy_(legacy) {}
    Step open(WindowContext& ctx) override {
        OA4_LOG_DEBUG("app", "window '{}': the remake's own window stands in (until package {})", entry_->name,
                      entry_->package);
        ctx.open_legacy(legacy_);
        return Step::close;
    }

private:
    const WindowEntry* entry_;
    LegacyWindow legacy_;
};

class SilentWindow final : public GameWindow {
public:
    explicit SilentWindow(const WindowEntry& entry) : entry_(&entry) {}
    Step open(WindowContext& /*ctx*/) override {
        OA4_LOG_TRACE("app", "window '{}' is not implemented yet (package {})", entry_->name, entry_->package);
        return Step::close;
    }

private:
    const WindowEntry* entry_;
};

}  // namespace

std::unique_ptr<GameWindow> make_stub_window(const WindowEntry& entry) {
    return std::make_unique<StubWindow>(entry);
}

std::unique_ptr<GameWindow> make_legacy_window(const WindowEntry& entry, LegacyWindow legacy) {
    return std::make_unique<LegacyHandOver>(entry, legacy);
}

std::unique_ptr<GameWindow> make_silent_window(const WindowEntry& entry) {
    return std::make_unique<SilentWindow>(entry);
}

}  // namespace oa4::app
