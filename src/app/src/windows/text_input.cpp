// Text input, window 19: the on-screen keyboard of the name buttons (ui.md 8.3). Needs the character grid widget
// of G0a; until then a stub.
#include "factories.hpp"

namespace oa4::app::factory {

std::unique_ptr<GameWindow> text_input(const WindowEntry& entry) {
    return make_stub_window(entry);
}

}  // namespace oa4::app::factory
