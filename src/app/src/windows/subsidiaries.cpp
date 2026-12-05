// Filialen: subsidiaries, windows 78 / 79 (ui.md 13). Package G6.
#include "factories.hpp"

namespace oa4::app::factory {

std::unique_ptr<GameWindow> subsidiaries(const WindowEntry& entry) {
    return make_stub_window(entry);
}

}  // namespace oa4::app::factory
