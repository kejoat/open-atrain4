// Every edition from the user's own copy (issue #302): A4_TEST_FILES_<EDITION ID> (id upper-case, '-' as '_') names
// its source, a CD image, a folder or the floppy disk images separated by ';', e.g. A4_TEST_FILES_DE_FLOPPY_V106 =
// "d1.ima;d2.ima;d3.ima;d4.ima;d5.ima". Each edition is skipped when its variable is not set. No game data in here.
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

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

std::string env_name(std::string_view edition) {
    std::string out = "A4_TEST_FILES_";
    for (const char c : edition) {
        out.push_back(c == '-' ? '_' : static_cast<char>(c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c));
    }
    return out;
}

std::unique_ptr<oa4::content::Source> open(const std::string& spec) {
    std::vector<std::filesystem::path> parts;
    for (std::size_t start = 0; start <= spec.size();) {
        const std::size_t end = std::min(spec.find(';', start), spec.size());
        if (end > start) {
            parts.emplace_back(spec.substr(start, end - start));
        }
        start = end + 1;
    }
    if (parts.size() > 1) {
        return oa4::content::open_floppy_source(parts);
    }
    return oa4::content::open_source(parts.at(0));
}

}  // namespace

TEST_CASE("real files of every edition identify completely (A4_TEST_FILES_<EDITION>)", "[content][real]") {
    const oa4::content::EditionDb db = oa4::content::EditionDb::builtin();
    std::size_t tested = 0;
    for (const oa4::content::Edition& e : db.editions()) {
        const std::string spec = env(env_name(e.id));
        if (spec.empty()) {
            continue;
        }
        INFO("edition " << e.id << " from " << spec);
        const auto source = open(spec);
        const oa4::content::Identification id = oa4::content::identify(*source, db, {.check_audio = false});
        REQUIRE(id.edition != nullptr);
        CHECK(id.edition->id == e.id);
        CHECK(id.exe_match);
        CHECK(id.complete());
        ++tested;
    }
    if (tested == 0) {
        SKIP("no A4_TEST_FILES_<EDITION> set");
    }
}
