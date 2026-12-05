// Börse: the stock market, STOCK.256 and windows 81 / 82 (ui.md 15.1). Package G8.
#include "factories.hpp"

namespace oa4::app::factory {

std::unique_ptr<GameWindow> stock_market(const WindowEntry& entry) {
    return make_stub_window(entry);
}

}  // namespace oa4::app::factory
