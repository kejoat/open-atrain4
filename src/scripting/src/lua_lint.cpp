#include "oa4/scripting/lua_lint.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "oa4/scripting/api.hpp"
#include "oa4/sim/commands/command.hpp"
#include "oa4/sim/rule_set.hpp"

namespace oa4::scripting {

namespace {

constexpr std::array kRules{
    LintRule{"no-library", LintSeverity::error, kInBoth,
             "`os`, `io`, `debug` and `package` do not exist in the sandbox: the call fails when it runs."},
    LintRule{"no-function", LintSeverity::error, kInBoth,
             "`load`, `loadfile`, `dofile`, `collectgarbage`, `warn` and `string.dump` do not exist in the sandbox."},
    LintRule{"sim-math", LintSeverity::error, kInSim,
             "`math.random`, `math.randomseed` and `sin cos tan asin acos atan exp log` do not exist in the sim "
             "context (their results differ between PCs); draw numbers with `oa4.random(lo, hi)`."},
    LintRule{"sim-pack", LintSeverity::error, kInSim,
             "`string.pack`, `string.unpack` or `string.packsize` with the option `l`, `L`, `T` or `!` without a "
             "size: their sizes differ between PCs, so the sim context refuses them; use sized options such as `i8`."},
    LintRule{"unknown-api", LintSeverity::error, kInBoth,
             "An `oa4.*` name the Lua API does not have in this context: a typo, or a ui function in a sim script "
             "(or the other way round). The reference is lua-api.md."},
    LintRule{"unknown-command", LintSeverity::error, kInUi,
             "`oa4.commands.<name>` with a name that is not a player command (list in lua-api.md)."},
    LintRule{"rule-key", LintSeverity::error, kInBoth,
             "`oa4.rules.get` with a literal key that is not in the rule catalogue (rules.md)."},
    LintRule{"float-division", LintSeverity::warning, kInSim,
             "`/` always gives a float. Floats cannot be stored in `oa4.storage` and effects take integers: use "
             "`//` (integer division)."},
    LintRule{"float-literal", LintSeverity::warning, kInSim,
             "A number with a decimal point or an exponent is a float (see `float-division`); use integers, e.g. "
             "per mille."},
    LintRule{"pairs-storage", LintSeverity::warning, kInSim,
             "`pairs(oa4.storage...)`: a load rebuilds the table from the save in sorted key order, so the visiting "
             "order can differ from the game that was not saved; sort the keys when the order matters."},
    LintRule{"state-outside-storage", LintSeverity::warning, kInSim,
             "A top-level `local` that a function changes (assignment, field assignment, `table.insert` / "
             "`table.remove`): it is lost on save/load, so the loaded game takes another course. Keep game state in "
             "`oa4.storage`; caches rebuilt in a `game.init` or `game.load` handler are fine and not reported."},
    LintRule{"text-key", LintSeverity::warning, kInBoth,
             "`oa4.text`, `oa4.messages.show`, `oa4.ui.message` or `oa4.ui.extras_entry` with a literal key that "
             "`texts/en.json` (member \"mod\") does not have: English players (and, without a German text, everyone) "
             "see `[key]`."},
    LintRule{"unterminated", LintSeverity::error, kInBoth,
             "A string or long comment that never ends; the check stops reading the file there (the load reports the "
             "syntax error)."},
    LintRule{"check-limit", LintSeverity::warning, kInBoth,
             "The check reads at most 1 MiB of a file and lists at most 500 findings per file; the rest is not "
             "checked."},
};

// Bounds of the check (security re-review R6): a crafted file must not make `mod check` slow or huge.
constexpr std::size_t kMaxSourceBytes = std::size_t{1} * 1024 * 1024;
constexpr std::size_t kMaxFindings = 500;
constexpr std::size_t kMaxTextKeys = 1000;
constexpr std::size_t kMaxNameInMessage = 120;
constexpr std::size_t kMaxSuffixSteps = 64;  // .field / [index] steps followed after a name (assignment targets)
constexpr std::size_t kNone = static_cast<std::size_t>(-1);

enum class Kind : std::uint8_t { name, number, string, op };

struct Token {
    Kind kind = Kind::op;
    std::string_view text;  // strings: the content between the quotes / brackets (escapes not decoded)
    int line = 0;
    bool is_float = false;
};

bool is_name_start(char c) noexcept {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}
bool is_digit(char c) noexcept {
    return c >= '0' && c <= '9';
}
bool is_name_char(char c) noexcept {
    return is_name_start(c) || is_digit(c);
}
bool is_hex(char c) noexcept {
    return is_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

class Lexer {
public:
    explicit Lexer(std::string_view src) : s_(src) {}

    // Tokens up to the end, or up to an unterminated string/comment (then `broken_line` is its start line).
    std::vector<Token> run() {
        std::vector<Token> out;
        while (true) {
            skip_space_and_comments();
            if (broken_line_ != 0 || i_ >= s_.size()) {
                return out;
            }
            const char c = s_[i_];
            const int line = line_;
            if (is_name_start(c)) {
                const std::size_t start = i_;
                while (i_ < s_.size() && is_name_char(s_[i_])) {
                    ++i_;
                }
                out.push_back({Kind::name, s_.substr(start, i_ - start), line, false});
            } else if (is_digit(c) || (c == '.' && i_ + 1 < s_.size() && is_digit(s_[i_ + 1]))) {
                out.push_back(number(line));
            } else if (c == '"' || c == '\'') {
                const std::size_t start = ++i_;
                while (i_ < s_.size() && s_[i_] != c) {
                    if (s_[i_] == '\\' && i_ + 1 < s_.size()) {
                        ++i_;
                    }
                    if (s_[i_] == '\n') {
                        ++line_;
                    }
                    ++i_;
                }
                if (i_ >= s_.size()) {
                    broken_line_ = line;
                    return out;
                }
                out.push_back({Kind::string, s_.substr(start, i_ - start), line, false});
                ++i_;
            } else if (c == '[' && long_bracket_level(i_) >= 0) {
                std::string_view content;
                if (!long_bracket(content)) {
                    broken_line_ = line;
                    return out;
                }
                out.push_back({Kind::string, content, line, false});
            } else {
                out.push_back({Kind::op, op(), line, false});
            }
        }
    }

    [[nodiscard]] int broken_line() const noexcept { return broken_line_; }

private:
    void skip_space_and_comments() {
        while (i_ < s_.size()) {
            const char c = s_[i_];
            if (c == '\n') {
                ++line_;
                ++i_;
            } else if (c == ' ' || c == '\t' || c == '\r' || c == '\f' || c == '\v') {
                ++i_;
            } else if (c == '-' && i_ + 1 < s_.size() && s_[i_ + 1] == '-') {
                i_ += 2;
                if (i_ < s_.size() && s_[i_] == '[' && long_bracket_level(i_) >= 0) {
                    const int line = line_;
                    std::string_view ignored;
                    if (!long_bracket(ignored)) {
                        broken_line_ = line;
                        return;
                    }
                } else {
                    while (i_ < s_.size() && s_[i_] != '\n') {
                        ++i_;
                    }
                }
            } else if (c == '#' && i_ == 0) {  // shebang line
                while (i_ < s_.size() && s_[i_] != '\n') {
                    ++i_;
                }
            } else {
                return;
            }
        }
    }

    // The level of a long bracket "[==[" starting at `at`, or -1.
    [[nodiscard]] int long_bracket_level(std::size_t at) const noexcept {
        std::size_t j = at + 1;
        int level = 0;
        while (j < s_.size() && s_[j] == '=') {
            ++level;
            ++j;
        }
        return j < s_.size() && s_[j] == '[' ? level : -1;
    }

    // Reads a long bracket at i_; false when it never closes.
    bool long_bracket(std::string_view& content) {
        const int level = long_bracket_level(i_);
        i_ += static_cast<std::size_t>(level) + 2;
        const std::string close = "]" + std::string(static_cast<std::size_t>(level), '=') + "]";
        const std::size_t end = s_.find(close, i_);
        if (end == std::string_view::npos) {
            return false;
        }
        content = s_.substr(i_, end - i_);
        line_ += static_cast<int>(std::count(content.begin(), content.end(), '\n'));
        i_ = end + close.size();
        return true;
    }

    Token number(int line) {
        const std::size_t start = i_;
        bool is_float = false;
        if (s_[i_] == '0' && i_ + 1 < s_.size() && (s_[i_ + 1] == 'x' || s_[i_ + 1] == 'X')) {
            i_ += 2;
            while (i_ < s_.size() && (is_hex(s_[i_]) || s_[i_] == '.' || s_[i_] == 'p' || s_[i_] == 'P' ||
                                      ((s_[i_] == '+' || s_[i_] == '-') && (s_[i_ - 1] == 'p' || s_[i_ - 1] == 'P')))) {
                is_float = is_float || s_[i_] == '.' || s_[i_] == 'p' || s_[i_] == 'P';
                ++i_;
            }
        } else {
            while (i_ < s_.size() && (is_digit(s_[i_]) || s_[i_] == '.' || s_[i_] == 'e' || s_[i_] == 'E' ||
                                      ((s_[i_] == '+' || s_[i_] == '-') && (s_[i_ - 1] == 'e' || s_[i_ - 1] == 'E')))) {
                is_float = is_float || s_[i_] == '.' || s_[i_] == 'e' || s_[i_] == 'E';
                ++i_;
            }
        }
        return {Kind::number, s_.substr(start, i_ - start), line, is_float};
    }

    std::string_view op() {
        static constexpr std::array<std::string_view, 10> kLong{
            "...", "..", "==", "~=", "<=", ">=", "//", "::", "<<", ">>"};
        for (const std::string_view o : kLong) {
            if (s_.substr(i_, o.size()) == o) {
                i_ += o.size();
                return s_.substr(i_ - o.size(), o.size());
            }
        }
        return s_.substr(i_++, 1);
    }

    std::string_view s_;
    std::size_t i_ = 0;
    int line_ = 1;
    int broken_line_ = 0;
};

bool is_op(const Token& t, std::string_view text) noexcept {
    return t.kind == Kind::op && t.text == text;
}
bool is_name(const Token& t, std::string_view text) noexcept {
    return t.kind == Kind::name && t.text == text;
}

// Lua 5.5's reserved words ('global' is one: the oa4-lua port builds with LUA_COMPAT_GLOBAL=0).
constexpr std::array<std::string_view, 23> kKeywords{
    "and", "break", "do",  "else", "elseif", "end",    "false",  "for",  "function", "global", "goto", "if",
    "in",  "local", "nil", "not",  "or",     "repeat", "return", "then", "true",     "until",  "while"};

bool is_keyword(std::string_view name) noexcept {
    return std::ranges::find(kKeywords, name) != kKeywords.end();
}

class Checker {
public:
    Checker(std::vector<Token> tokens, Context context) : t_(std::move(tokens)), context_(context) { match_brackets(); }

    LintResult run() {
        collect_declarations();
        for (std::size_t i = 0; i < t_.size(); ++i) {
            const Token& tok = t_[i];
            if (tok.kind == Kind::number && tok.is_float) {
                add("float-literal", tok.line, std::format("{} is a float", tok.text));
            } else if (is_op(tok, "/")) {
                add("float-division", tok.line, "`/` gives a float");
            } else if (tok.kind == Kind::name && !is_keyword(tok.text) && expression_start(i)) {
                check_chain(i);
            }
        }
        check_state_outside_storage();
        std::ranges::stable_sort(result_.findings, {}, &LintFinding::line);
        return std::move(result_);
    }

    void add(std::string_view rule_id, int line, std::string message) {
        const LintRule* rule = find_lint_rule(rule_id);
        const std::uint8_t bit = context_ == Context::sim ? kInSim : kInUi;
        if (rule == nullptr || (rule->contexts & bit) == 0 || !seen_.emplace(rule->id, line).second) {
            return;
        }
        if (result_.findings.size() >= kMaxFindings) {
            if (!findings_capped_) {
                findings_capped_ = true;
                const LintRule* limit = find_lint_rule("check-limit");
                result_.findings.push_back({.rule = limit->id,
                                            .severity = limit->severity,
                                            .line = line,
                                            .message = std::format("more than {} findings; the rest of the file is "
                                                                   "not listed",
                                                                   kMaxFindings)});
            }
            return;
        }
        result_.findings.push_back(
            {.rule = rule->id, .severity = rule->severity, .line = line, .message = std::move(message)});
    }

private:
    // One forward pass with a bracket stack: the innermost open bracket before each token and the closing partner of
    // each '[' (the per-token questions below are then O(1), not a backward scan each: quadratic on crafted files).
    void match_brackets() {
        enclosing_.assign(t_.size(), '\0');
        match_.assign(t_.size(), kNone);
        std::vector<std::size_t> open;
        for (std::size_t i = 0; i < t_.size(); ++i) {
            enclosing_[i] = open.empty() ? '\0' : t_[open.back()].text.front();
            const Token& t = t_[i];
            if (t.kind != Kind::op) {
                continue;
            }
            if (t.text == "(" || t.text == "[" || t.text == "{") {
                open.push_back(i);
            } else if ((t.text == ")" || t.text == "]" || t.text == "}") && !open.empty()) {
                match_[open.back()] = i;
                open.pop_back();
            }
        }
    }

    // The token after a function's name (`function a.b:c(`): its '(' or kNone.
    [[nodiscard]] std::size_t function_paren(std::size_t i) const noexcept {
        std::size_t j = i + 1;
        while (j < t_.size() && (t_[j].kind == Kind::name || is_op(t_[j], ".") || is_op(t_[j], ":"))) {
            ++j;
        }
        return j < t_.size() && is_op(t_[j], "(") ? j : kNone;
    }

    // Parameter names after the '(' at `paren` (names, ',' and '...' only; stops at anything else).
    template <typename Fn>
    void each_parameter(std::size_t paren, Fn&& fn) const {
        if (paren == kNone) {
            return;
        }
        for (std::size_t j = paren + 1; j < t_.size(); ++j) {
            if (t_[j].kind == Kind::name) {
                fn(t_[j].text);
            } else if (!is_op(t_[j], ",") && !is_op(t_[j], "...")) {
                return;
            }
        }
    }

    // A name that starts a primary expression: not a field (`x.os`, `x:os`) and not a table key (`{ os = 1 }`).
    [[nodiscard]] bool expression_start(std::size_t i) const noexcept {
        if (i > 0 &&
            (is_op(t_[i - 1], ".") || is_op(t_[i - 1], ":") || is_op(t_[i - 1], "::") || is_name(t_[i - 1], "goto"))) {
            return false;
        }
        const bool key = i + 1 < t_.size() && is_op(t_[i + 1], "=") && i > 0 &&
                         (is_op(t_[i - 1], "{") || is_op(t_[i - 1], ",") || is_op(t_[i - 1], ";"));
        return !key || enclosing_[i] != '{';
    }

    // Names declared as locals, parameters or loop variables anywhere (they shadow the globals of the rules), and the
    // locals of the main chunk's top level.
    void collect_declarations() {
        std::size_t blocks = 0;  // open blocks; top-level locals are declared at 0
        for (std::size_t i = 0; i < t_.size(); ++i) {
            const Token& tok = t_[i];
            if (tok.kind != Kind::name) {
                continue;
            }
            const auto declare = [&](std::string_view name) { declared_.emplace(name); };
            if (tok.text == "local") {
                std::size_t j = i + 1;
                if (j < t_.size() && is_name(t_[j], "function")) {
                    if (j + 1 < t_.size() && t_[j + 1].kind == Kind::name) {
                        declare(t_[j + 1].text);
                    }
                    continue;
                }
                while (j < t_.size() && t_[j].kind == Kind::name) {  // local a, b <const>, c = ...
                    declare(t_[j].text);
                    if (blocks == 0) {
                        top_level_.emplace(t_[j].text);
                    }
                    if (j + 1 < t_.size() && is_op(t_[j + 1], "<")) {  // skip the attribute
                        j += 3;
                    }
                    if (j + 1 >= t_.size() || !is_op(t_[j + 1], ",")) {
                        break;
                    }
                    j += 2;
                }
            } else if (tok.text == "for") {
                for (std::size_t j = i + 1; j < t_.size() && t_[j].kind == Kind::name && !is_name(t_[j], "in");
                     j += 2) {
                    declared_.emplace(t_[j].text);
                    if (j + 1 >= t_.size() || !is_op(t_[j + 1], ",")) {
                        break;
                    }
                }
            } else if (tok.text == "function") {
                ++blocks;
                const std::size_t j = i + 1;
                if (j < t_.size() && t_[j].kind == Kind::name && (j + 1 >= t_.size() || is_op(t_[j + 1], "("))) {
                    declared_.emplace(t_[j].text);  // function name() ... end: a global or local name
                }
                each_parameter(function_paren(i), [this](std::string_view name) { declared_.emplace(name); });
            } else if (tok.text == "do" || tok.text == "if" || tok.text == "repeat") {
                ++blocks;
            } else if ((tok.text == "end" || tok.text == "until") && blocks > 0) {
                --blocks;
            }
        }
    }

    [[nodiscard]] bool global(std::string_view name) const { return !declared_.contains(name); }

    // name(.name)* starting at i: checks globals, oa4.* names, rule keys and text keys.
    void check_chain(std::size_t i) {
        std::vector<std::string_view> chain{t_[i].text};
        std::size_t j = i + 1;
        while (j + 1 < t_.size() && is_op(t_[j], ".") && t_[j + 1].kind == Kind::name) {
            chain.push_back(t_[j + 1].text);
            j += 2;
        }
        const int line = t_[i].line;
        const std::string_view head = chain.front();
        if (!global(head)) {
            return;
        }
        std::string dotted(head);
        for (std::size_t k = 1; k < chain.size() && dotted.size() < kMaxNameInMessage; ++k) {
            dotted += ".";
            dotted += chain[k];
        }
        if (head == "os" || head == "io" || head == "debug" || head == "package") {
            add("no-library", line, std::format("`{}` is not available", dotted));
        } else if (chain.size() == 1 && (head == "load" || head == "loadfile" || head == "dofile" ||
                                         head == "collectgarbage" || head == "warn")) {
            add("no-function", line, std::format("`{}` is not available", head));
        } else if (head == "string" && chain.size() > 1 && chain[1] == "dump") {
            add("no-function", line, "`string.dump` is not available");
        } else if (head == "string" && chain.size() == 2 &&
                   (chain[1] == "pack" || chain[1] == "unpack" || chain[1] == "packsize")) {
            if (const Token* format = literal_arg(j); format != nullptr && platform_pack_format(format->text)) {
                add("sim-pack", line,
                    std::format("`string.{}` format \"{}\" has a platform-dependent option", chain[1],
                                format->text.substr(0, 40)));
            }
        } else if (head == "math" && chain.size() > 1) {
            static constexpr std::array<std::string_view, 10> kSimMath{"random", "randomseed", "sin",  "cos", "tan",
                                                                       "asin",   "acos",       "atan", "exp", "log"};
            if (std::ranges::find(kSimMath, chain[1]) != kSimMath.end()) {
                add("sim-math", line, std::format("`math.{}` is not available in the sim context", chain[1]));
            }
        } else if (head == "oa4") {
            check_api(chain, dotted, line);
            check_literal_args(dotted, j, line);
        } else if (head == "pairs" && chain.size() == 1 && j + 3 < t_.size() && is_op(t_[j], "(") &&
                   is_name(t_[j + 1], "oa4") && is_op(t_[j + 2], ".") && is_name(t_[j + 3], "storage")) {
            add("pairs-storage", line, "`pairs` over `oa4.storage`");
        }
    }

    void check_api(const std::vector<std::string_view>& chain, const std::string& dotted, int line) {
        if (chain.size() < 2) {
            return;
        }
        const std::uint8_t bit = context_ == Context::sim ? kInSim : kInUi;
        const std::string_view context_name = to_string(context_);
        if (chain[1] == "commands") {
            if (const ApiEntry* e = find_api("oa4.commands.<name>"); e == nullptr || (e->contexts & bit) == 0) {
                add("unknown-api", line, std::format("`oa4.commands` does not exist in the {} context", context_name));
            } else if (chain.size() > 2) {
                const auto names = sim::cmd::mod_command_names();
                if (std::ranges::find(names, chain[2]) == names.end()) {
                    add("unknown-command", line, std::format("`{}` is not a player command", chain[2]));
                }
            }
            return;
        }
        // The longest registered prefix decides: below a value (oa4.storage.x, oa4.mod.settings.x) anything goes; a
        // table such as oa4.economy only exists as the prefix of its functions.
        std::string prefix = "oa4";
        for (std::size_t k = 1; k < chain.size(); ++k) {
            prefix += ".";
            prefix += chain[k];
            if (const ApiEntry* e = find_api(prefix)) {
                if ((e->contexts & bit) == 0) {
                    add("unknown-api", line,
                        std::format("`{}` exists only in the {} context", prefix,
                                    context_ == Context::sim ? "ui" : "sim"));
                }
                return;
            }
            const bool is_table = std::ranges::any_of(api_registry(), [&](const ApiEntry& e) {
                return e.name.size() > prefix.size() && e.name.starts_with(prefix) && e.name[prefix.size()] == '.' &&
                       (e.contexts & bit) != 0;
            });
            if (!is_table) {
                add("unknown-api", line,
                    std::format("`{}` is not part of the Lua API in the {} context{}", prefix, context_name,
                                prefix == dotted ? "" : std::format(" (in `{}`)", dotted)));
                return;
            }
        }
    }

    // The literal first argument of a call whose name ends before token j (f "x" or f("x", ...)), or nullptr.
    [[nodiscard]] const Token* literal_arg(std::size_t j) const noexcept {
        if (j < t_.size() && t_[j].kind == Kind::string) {
            return &t_[j];  // f "key"
        }
        if (j + 1 < t_.size() && is_op(t_[j], "(") && t_[j + 1].kind == Kind::string && j + 2 < t_.size() &&
            (is_op(t_[j + 2], ")") || is_op(t_[j + 2], ","))) {
            return &t_[j + 1];
        }
        return nullptr;
    }

    // A string.pack format with an option the sandbox refuses in the sim context (library.cpp, check_pack_format).
    [[nodiscard]] static bool platform_pack_format(std::string_view format) noexcept {
        for (std::size_t i = 0; i < format.size(); ++i) {
            const char c = format[i];
            if (c == 'l' || c == 'L' || c == 'T' ||
                (c == '!' && (i + 1 >= format.size() || !is_digit(format[i + 1])))) {
                return true;
            }
        }
        return false;
    }

    // oa4.rules.get("key"), oa4.text("key", ...) and the other text functions with a literal first argument.
    void check_literal_args(const std::string& dotted, std::size_t j, int line) {
        const Token* literal = literal_arg(j);
        if (literal == nullptr) {
            return;
        }
        const std::string key(literal->text);
        if (dotted == "oa4.rules.get") {
            const auto catalogue = sim::RuleSet::catalogue();
            if (std::ranges::none_of(catalogue, [&](const sim::RuleDef& d) { return d.key == key; })) {
                add("rule-key", line, std::format("\"{}\" is not a rule key", key));
            }
        } else if ((dotted == "oa4.text" || dotted == "oa4.messages.show" || dotted == "oa4.ui.message" ||
                    dotted == "oa4.ui.extras_entry") &&
                   result_.text_keys.size() < kMaxTextKeys) {
            result_.text_keys.push_back({.line = line, .function = dotted, .key = key});
        }
    }

    // Top-level locals changed inside a function that is not a game.init / game.load handler.
    // Scopes are followed in source order, so a local or parameter of the same name hides the top-level local only
    // where Lua would (from its declaration to the end of its block).
    void check_state_outside_storage() {
        struct Block {
            bool function = false;
            bool lifecycle = false;  // inside a game.init / game.load handler: caches may be filled
            std::set<std::string, std::less<>> names;
        };
        std::vector<Block> blocks;
        std::set<std::string, std::less<>> loop_names;  // of a `for`, until its `do` opens the block
        // Counters instead of a walk over all open blocks per name (deep nesting made that quadratic).
        std::map<std::string, std::size_t, std::less<>> shadows;  // name -> open blocks that declare it
        std::size_t functions = 0;                                // open function blocks
        const auto shadowed = [&shadows](std::string_view name) {
            const auto it = shadows.find(name);
            return it != shadows.end() && it->second > 0;
        };
        const auto declare = [&blocks, &shadows](std::string_view name) {
            if (blocks.back().names.emplace(name).second) {
                ++shadows[std::string(name)];
            }
        };
        const auto push = [&](Block b) {
            for (const std::string& name : b.names) {
                ++shadows[name];
            }
            functions += b.function ? 1U : 0U;
            blocks.push_back(std::move(b));
        };
        const auto pop = [&] {
            for (const std::string& name : blocks.back().names) {
                --shadows.find(name)->second;
            }
            functions -= blocks.back().function ? 1U : 0U;
            blocks.pop_back();
        };
        for (std::size_t i = 0; i < t_.size(); ++i) {
            const Token& tok = t_[i];
            if (tok.kind != Kind::name) {
                continue;
            }
            const bool lifecycle = !blocks.empty() && blocks.back().lifecycle;
            if (tok.text == "function") {
                Block b{.function = true, .lifecycle = lifecycle || lifecycle_handler(i), .names = {}};
                each_parameter(function_paren(i), [&b](std::string_view name) { b.names.emplace(name); });
                push(std::move(b));
                continue;
            }
            if (tok.text == "for") {
                for (std::size_t j = i + 1; j < t_.size() && t_[j].kind == Kind::name && !is_name(t_[j], "in");
                     j += 2) {
                    loop_names.emplace(t_[j].text);
                    if (j + 1 >= t_.size() || !is_op(t_[j + 1], ",")) {
                        break;
                    }
                }
                continue;
            }
            if (tok.text == "do" || tok.text == "if" || tok.text == "repeat") {
                push({.function = false, .lifecycle = lifecycle, .names = std::exchange(loop_names, {})});
                continue;
            }
            if ((tok.text == "end" || tok.text == "until") && !blocks.empty()) {
                pop();
                continue;
            }
            if (tok.text == "local") {
                if (blocks.empty()) {
                    continue;  // top-level locals: collect_declarations
                }
                std::size_t j = i + 1;
                if (j < t_.size() && is_name(t_[j], "function")) {
                    ++j;  // local function f: f is a local of this block
                }
                while (j < t_.size() && t_[j].kind == Kind::name) {
                    declare(t_[j].text);
                    if (j + 1 >= t_.size() || !is_op(t_[j + 1], ",")) {
                        break;
                    }
                    j += 2;
                }
                continue;
            }
            const bool in_function = functions > 0;
            if (!in_function || lifecycle || !top_level_.contains(tok.text) || shadowed(tok.text) ||
                !expression_start(i)) {
                continue;
            }
            if (assigned_at(i) || table_mutation_at(i)) {
                add("state-outside-storage", tok.line,
                    std::format("top-level local `{}` is changed here and lost on save/load", tok.text));
            }
        }
    }

    // `function` at i is the handler of oa4.on("game.init" | "game.load", function ...).
    [[nodiscard]] bool lifecycle_handler(std::size_t i) const noexcept {
        if (i < 6) {
            return false;
        }
        const Token& hook = t_[i - 2];
        return is_op(t_[i - 1], ",") && hook.kind == Kind::string &&
               (hook.text == "game.init" || hook.text == "game.load") && is_op(t_[i - 3], "(") &&
               is_name(t_[i - 4], "on") && is_op(t_[i - 5], ".") && is_name(t_[i - 6], "oa4");
    }

    // name, name.field..., name[...]... followed by `=`.
    [[nodiscard]] bool assigned_at(std::size_t i) const noexcept {
        std::size_t j = i + 1;
        for (std::size_t steps = 0; j < t_.size() && steps < kMaxSuffixSteps; ++steps) {
            if (is_op(t_[j], ".") && j + 1 < t_.size() && t_[j + 1].kind == Kind::name) {
                j += 2;
            } else if (is_op(t_[j], "[") && match_[j] != kNone) {
                j = match_[j] + 1;
            } else {
                break;
            }
        }
        return j < t_.size() && is_op(t_[j], "=");
    }

    // table.insert(name, ...) / table.remove(name ...).
    [[nodiscard]] bool table_mutation_at(std::size_t i) const noexcept {
        return i >= 4 && is_op(t_[i - 1], "(") && is_op(t_[i - 3], ".") && is_name(t_[i - 4], "table") &&
               (is_name(t_[i - 2], "insert") || is_name(t_[i - 2], "remove"));
    }

    std::vector<Token> t_;
    Context context_;
    std::set<std::string, std::less<>> declared_;
    std::set<std::string, std::less<>> top_level_;
    std::vector<char> enclosing_;     // per token: innermost open bracket before it ('(', '[', '{' or 0)
    std::vector<std::size_t> match_;  // per '[' token: its ']' (kNone if unclosed)
    std::set<std::pair<std::string_view, int>> seen_;  // (rule, line) of the findings so far
    bool findings_capped_ = false;
    LintResult result_;
};

}  // namespace

std::string_view to_string(LintSeverity severity) noexcept {
    return severity == LintSeverity::error ? "error" : "warning";
}

std::span<const LintRule> lint_rules() noexcept {
    return kRules;
}

const LintRule* find_lint_rule(std::string_view id) noexcept {
    const auto it = std::ranges::find(kRules, id, &LintRule::id);
    return it == kRules.end() ? nullptr : &*it;
}

std::string lint_rules_markdown() {
    std::string out = "| Rule | Severity | Context | What it finds |\n|---|---|---|---|\n";
    for (const LintRule& r : kRules) {
        const std::string_view contexts = r.contexts == kInBoth ? "sim, ui" : r.contexts == kInSim ? "sim" : "ui";
        out += std::format("| `{}` | {} | {} | {} |\n", r.id, to_string(r.severity), contexts, r.summary);
    }
    return out;
}

LintResult lint_lua(std::string_view source, Context context) {
    const bool cut = source.size() > kMaxSourceBytes;
    if (cut) {
        source = source.substr(0, kMaxSourceBytes);
        if (const std::size_t newline = source.rfind('\n'); newline != std::string_view::npos) {
            source = source.substr(0, newline + 1);  // whole lines only
        }
    }
    Lexer lexer(source);
    std::vector<Token> tokens = lexer.run();
    const int broken = lexer.broken_line();
    Checker checker(std::move(tokens), context);
    if (cut) {
        checker.add("check-limit", 1,
                    std::format("the file has more than {} bytes; only the first {} are checked", kMaxSourceBytes,
                                source.size()));
    }
    if (broken != 0 && !cut) {
        checker.add("unterminated", broken, "a string or long comment starts here and never ends");
    }
    return checker.run();
}

}  // namespace oa4::scripting
