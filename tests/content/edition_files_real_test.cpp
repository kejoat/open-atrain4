// The recorded file lists of the installed builds against the user's own copies (issues #298, #299). Each case is
// skipped when its folder is not given. Environment: A4_TEST_FILES_<EDITION ID> (upper-case, '-' as '_') = the game
// folder of that edition, e.g. A4_TEST_FILES_EN_FLOPPY_V1122, A4_TEST_FILES_US_CEO_NETPLAY, A4_TEST_FILES_EN_FLOPPY_A.
// No game data in here: only the identification result.
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <filesystem>
#include <string>

#include "oa4/content/edition.hpp"
#include "oa4/content/identify.hpp"
#include "oa4/content/source.hpp"

namespace {

std::string env(const std::string& name) {
#ifdef _WIN32
    char* raw = nullptr;
    std::size_t len = 0;
    std::string out;
    if (_dupenv_s(&raw, &len, name.c_str()) == 0 && raw != nullptr) {
        out = raw;
        std::free(raw);  // NOLINT(cppcoreguidelines-no-malloc)
    }
    return out;
#else
    const char* v = std::getenv(name.c_str());  // NOLINT(concurrency-mt-unsafe)
    return v != nullptr ? v : "";
#endif
}

void check_edition(const std::string& id, std::size_t files, bool expect_netplay_exe) {
    std::string var = "A4_TEST_FILES_";
    for (const char c : id) {
        var.push_back(c == '-' ? '_' : static_cast<char>(c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c));
    }
    const std::string folder = env(var);
    if (folder.empty() || !std::filesystem::is_directory(folder)) {
        SKIP(var << " is not set");
    }
    const auto db = oa4::content::EditionDb::builtin();
    const auto source = oa4::content::open_source(folder);
    const oa4::content::Identification ident = oa4::content::identify(*source, db, {.check_audio = false});
    REQUIRE(ident.edition != nullptr);
    CHECK(ident.edition->id == id);
    CHECK(ident.exe_match);
    CHECK(!ident.edition->exe_only);
    CHECK(ident.edition->files.size() == files);
    CHECK(ident.complete());
    CHECK(ident.count(oa4::content::CheckStatus::missing) == 0);
    CHECK(ident.count(oa4::content::CheckStatus::mismatch) == 0);
    if (expect_netplay_exe) {
        CHECK(source->find("NETPLAY.EXE") != nullptr);
    }
}

}  // namespace

TEST_CASE("English floppy v1.122: the recorded file list matches the own copy", "[content][identify][real]") {
    check_edition("en-floppy-v1122", 556, false);
}

TEST_CASE("English floppy build A: the recorded file list matches the own copy", "[content][identify][real]") {
    check_edition("en-floppy-a", 561, false);
}

TEST_CASE("US C.E.O. standalone install: the recorded file list matches the own copy", "[content][identify][real]") {
    check_edition("us-ceo-netplay", 594, true);
}
