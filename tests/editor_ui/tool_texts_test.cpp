// The editor's UI texts (texts.cpp shell table, tool_texts.hpp tool tables): every entry has German and English text
// that fits its widget. Short entries are labels (one line in a panel of the default width); longer ones are wrapped
// hints and only get an upper bound.
#include "oa4/editor_ui/tool_texts.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/editor_ui/texts.hpp"

using namespace oa4::editor_ui;

namespace {

constexpr std::size_t kLabelMax = 60;    // characters of a label (one line in a panel of the default width)
constexpr std::size_t kLabelLimit = 60;  // longer entries are wrapped hints and messages
constexpr std::size_t kHintMax = 400;

// Characters, not bytes (UTF-8 continuation bytes do not count).
std::size_t chars(std::string_view s) {
    std::size_t n = 0;
    for (const char c : s) {
        n += (static_cast<unsigned char>(c) & 0xC0U) != 0x80U ? 1U : 0U;
    }
    return n;
}

void check_text(std::string_view de, std::string_view en, const std::string& what) {
    INFO(what);
    REQUIRE_FALSE(de.empty());
    REQUIRE_FALSE(en.empty());
    for (const std::string_view t : {de, en}) {
        const std::size_t n = chars(t);
        if (n <= kLabelLimit) {
            CHECK(n <= kLabelMax);
        } else {
            CHECK(n <= kHintMax);
        }
    }
    // German texts use real umlauts, not transliterations of the common ones.
    for (const std::string_view bad : {"Gebaeude", "Strasse", "Faellig", "fuer ", "ueber", "anschliess"}) {
        CHECK(de.find(bad) == std::string_view::npos);
    }
}

}  // namespace

TEST_CASE("every shell text has both languages and fits", "[editor_ui][texts]") {
    for (std::size_t i = 0; i < static_cast<std::size_t>(Str::count_); ++i) {
        const auto id = static_cast<Str>(i);
        check_text(tr(id, Lang::de), tr(id, Lang::en), "Str #" + std::to_string(i));
    }
}

TEST_CASE("every tool text has both languages and fits", "[editor_ui][texts]") {
    const std::vector<UiText> all = tt::all_tool_texts();
    CHECK(all.size() > 100);
    std::size_t i = 0;
    for (const UiText& t : all) {
        REQUIRE(t.de != nullptr);
        REQUIRE(t.en != nullptr);
        check_text(t.de, t.en, "tool text #" + std::to_string(i++));
    }
}
