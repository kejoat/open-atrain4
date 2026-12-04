#pragma once
// Edition database for CLI commands: the built-in manifests plus an optional folder (--editions <dir>).
#include <filesystem>

#include "args.hpp"
#include "oa4/content/edition.hpp"

namespace oa4::cli {

inline content::EditionDb load_edition_db(const ParsedArgs& args) {
    content::EditionDb db = content::EditionDb::builtin();
    if (const auto dir = args.value("--editions")) {
        db.load_dir(std::filesystem::path(*dir));
    }
    return db;
}

}  // namespace oa4::cli
