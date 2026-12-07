#pragma once
// JSON form of player command lists (replays, tests, `openA4-cli sim run --commands`):
//
//   {"format": "openA4-commands", "version": 1,
//    "commands": [{"tick": 120, "cmd": "loan_take", "amount": 100000, "term": 2},
//                 {"tick": 400, "free": true, "cmd": "track_drag", "tool": 0, "x": 40, "ys": 34, ...}]}
//
// A bare array of entries is accepted too. Fields left out keep the command's defaults; "free" defaults to false.
// set_rule writes its option as the id ({"cmd": "set_rule", "option": "tweak.no_tax", "value": 1}); the reader takes
// the id (an unknown one is an error) or the integer key.

#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/save/json.hpp"
#include "oa4/sim/commands/command.hpp"

namespace oa4::save {

[[nodiscard]] Json commands_to_json(std::span<const sim::cmd::Issued> commands);
// Throws formats::FormatError naming the entry index and the problem.
[[nodiscard]] std::vector<sim::cmd::Issued> commands_from_json(const Json& json);
[[nodiscard]] std::vector<sim::cmd::Issued> parse_commands(std::string_view text);

}  // namespace oa4::save
