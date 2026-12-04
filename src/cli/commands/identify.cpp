// identify <source>: names the edition of a CD image, CD drive or folder and lists missing/different/unknown files.
#include "oa4/content/identify.hpp"

#include <array>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>

#include "args.hpp"
#include "command.hpp"
#include "edition_db.hpp"
#include "oa4/content/json.hpp"
#include "oa4/core/log.hpp"

namespace {

using oa4::content::CheckStatus;
using oa4::content::Identification;

std::string to_json(const Identification& id) {
    oa4::content::JsonWriter w(true);
    w.begin_object().key("source").value(id.source->name()).key("type").value(id.source->type());
    w.key("edition").value(id.edition != nullptr ? id.edition->id : std::string{});
    w.key("exe_match").value(id.exe_match).key("installed_layout").value(id.installed_layout);
    w.key("root").value(id.root).key("exe").value(id.exe_found).key("exe_sha256").value(id.exe_sha256);
    w.key("complete").value(id.complete());
    w.key("ok").value(std::uint64_t{id.count(CheckStatus::ok)});
    w.key("missing").begin_array();
    for (const auto& c : id.files) {
        if (c.status == CheckStatus::missing) {
            w.begin_object().key("path").value(c.file->path).key("kind").value(to_string(c.file->kind));
            w.key("needed").value(is_imported(c.file->kind)).end_object();
        }
    }
    w.end_array().key("different").begin_array();
    for (const auto& c : id.files) {
        if (c.status == CheckStatus::mismatch) {
            w.begin_object().key("path").value(c.file->path).key("size").value(c.source_file->size);
            w.key("expected_size").value(c.file->size).key("sha256").value(c.actual_sha256);
            w.key("expected_sha256").value(c.file->sha256).end_object();
        }
    }
    w.end_array().key("unknown").begin_array();
    for (const auto& u : id.unknown) {
        w.value(u);
    }
    w.end_array().key("audio").begin_array();
    for (const auto& a : id.audio) {
        w.begin_object().key("track").value(a.track->number).key("status").value(to_string(a.status));
        w.key("sectors")
            .value(std::uint64_t{a.actual_sectors})
            .key("expected_sectors")
            .value(std::uint64_t{a.track->sectors});
        w.end_object();
    }
    w.end_array().end_object();
    return w.str() + "\n";
}

int run(const oa4::cli::Context& ctx) {
    std::string error;
    constexpr std::array<std::string_view, 1> kValues{"--editions"};
    constexpr std::array<std::string_view, 2> kFlags{"--json", "--no-audio"};
    const auto args = oa4::cli::parse_args(ctx.args, kValues, kFlags, error);
    if (!args || args->positional.size() != 1) {
        OA4_LOG_ERROR("cli", "identify: {} (usage: identify <source> [--json] [--no-audio] [--editions <dir>])",
                      error.empty() ? "expected exactly one source" : error);
        return oa4::cli::kExitUsage;
    }
    const oa4::content::EditionDb db = oa4::cli::load_edition_db(*args);
    std::unique_ptr<oa4::content::Source> source;
    try {
        source = oa4::content::open_source(std::filesystem::path(args->positional[0]));
    } catch (const oa4::content::ContentError& e) {
        OA4_LOG_ERROR("cli", "identify: {}", e.what());
        return oa4::cli::kExitSource;
    }
    const oa4::content::IdentifyOptions options{.check_audio = !args->has("--no-audio")};
    const Identification id = oa4::content::identify(*source, db, options);
    oa4::cli::out(args->has("--json") ? to_json(id) : oa4::content::describe(id));
    return id.complete() ? oa4::cli::kExitOk : oa4::cli::kExitSource;
}

const oa4::cli::Registration kRegistration{
    {.name = "identify",
     .arguments = "<source> [--json] [--no-audio] [--editions <dir>]",
     .summary = "name the edition of a CD image/drive/folder; exit 3 if unknown or incomplete",
     .run = &run}};

}  // namespace
