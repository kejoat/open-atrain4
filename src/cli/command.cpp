#include "command.hpp"

#include <algorithm>

namespace oa4::cli {

namespace {

// Function-local static: registrations from other translation units may run before any namespace-scope object here.
std::vector<Command>& registry() {
    static std::vector<Command> commands;
    return commands;
}

}  // namespace

Registration::Registration(const Command& command) {
    registry().push_back(command);
}

std::vector<Command> commands() {
    std::vector<Command> sorted = registry();
    std::ranges::sort(sorted, {}, &Command::name);
    return sorted;
}

const Command* find_command(std::string_view name) {
    const auto& all = registry();
    const auto it = std::ranges::find(all, name, &Command::name);
    return it == all.end() ? nullptr : &*it;
}

}  // namespace oa4::cli
