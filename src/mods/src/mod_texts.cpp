#include "oa4/mods/mod_texts.hpp"

#include <algorithm>
#include <charconv>
#include <format>
#include <string>

#include "oa4/core/log.hpp"
#include "oa4/formats/font.hpp"
#include "oa4/mods/json_value.hpp"

namespace oa4::mods {

namespace {

// A plain sentinel instead of std::optional: GCC 13 release builds report a false -Wmaybe-uninitialized for the
// optional's payload once two of them are copied into a std::pair key. Indices have at most 6 digits.
constexpr std::uint32_t kNoIndex = 0xFFFFFFFFU;

std::uint32_t parse_index(std::string_view s) {
    std::uint32_t v = 0;
    const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
    if (ec != std::errc{} || end != s.data() + s.size() || s.empty() || s.size() > 6) {
        return kNoIndex;
    }
    return v;
}

// Rejected entries listed per texts file; the rest of a broken file is skipped.
constexpr std::size_t kMaxRejectionsPerFile = 50;

bool is_message_file(std::string_view upper) {
    return upper == "DIALH.TXT" || upper == "DIALF.TXT" || upper == "PNAME.TXT";
}

}  // namespace

void ModTexts::reject(const ModText& where, std::string key, std::string reason) {
    // Keys and quoted texts come from the mod: control characters escaped, cut (log and mod check report).
    key = log::untrusted(key, 128);
    reason = log::untrusted(reason, 400);
    OA4_LOG_WARN("mods", "{}: {} {}: rejected: {}", where.layer, where.file, key.empty() ? "(whole file)" : key,
                 reason);
    rejections_.push_back(
        {.layer = where.layer, .file = where.file, .key = std::move(key), .reason = std::move(reason)});
}

ModTexts ModTexts::load(const content::Vfs& vfs, std::string_view lang) {
    OA4_LOG_SCOPE("ModTexts::load", "lang={}", lang);
    ModTexts out;
    const std::string path = std::format("texts/{}.json", lang);
    std::vector<content::VfsFile> layers = vfs.find_all(path);
    std::ranges::reverse(layers);  // bottom to top: later mods win
    for (const content::VfsFile& f : layers) {
        if (f.layer->id() == "base") {
            continue;
        }
        const ModText where{.game_text = {}, .utf8 = {}, .layer = f.layer->label(), .file = f.path};
        std::vector<std::uint8_t> bytes;
        if (const auto error = vfs.read(f, bytes)) {
            out.reject(where, {}, *error);
            continue;
        }
        if (bytes.size() > kMaxDataFileBytes) {
            out.reject(where, {}, std::format("{} bytes, more than the limit of {}", bytes.size(), kMaxDataFileBytes));
            continue;
        }
        const std::size_t rejected_before = out.rejections_.size();
        const JsonParseResult parsed =
            parse_json(std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
        if (!parsed.value || !parsed.value->is_object()) {
            out.reject(where, {}, parsed.value ? std::string{"the file must hold a JSON object"} : parsed.error);
            continue;
        }
        for (const JsonMember& group : parsed.value->members) {
            if (group.key != "fmt" && group.key != "messages" && group.key != "remake" && group.key != "mod") {
                out.reject(where, group.key,
                           "unknown member; allowed are \"fmt\", \"messages\", \"remake\" and \"mod\"");
                continue;
            }
            if (!group.value.is_object()) {
                out.reject(where, group.key, "must be an object of texts");
                continue;
            }
            for (const JsonMember& entry : group.value.members) {
                if (out.rejections_.size() - rejected_before >= kMaxRejectionsPerFile) {
                    break;  // a file full of bad entries: the first ones say enough (no log flood)
                }
                const std::string key = group.key + "/" + entry.key;
                if (!entry.value.is_string()) {
                    out.reject(where, key, std::format("value {} is not a string", json_excerpt(entry.value)));
                    continue;
                }
                ModText text = where;
                text.utf8 = entry.value.string;
                text.game_text = formats::utf8_to_game_text(text.utf8);
                if (formats::game_text_to_utf8(text.game_text) != text.utf8) {
                    out.reject(where, key, std::format("\"{}\" has characters the game font does not have", text.utf8));
                    continue;
                }
                const std::size_t slash = entry.key.rfind('/');
                if (group.key == "mod") {
                    if (entry.key.empty()) {
                        out.reject(where, key, "empty key");
                        continue;
                    }
                    out.mod_[{f.layer->id(), entry.key}] = std::move(text);
                    continue;
                }
                if (group.key == "remake") {
                    if (entry.key.empty() || entry.key.size() > 64) {
                        out.reject(where, key, "the key must be a text id such as \"bank_closed\"");
                        continue;
                    }
                    if (!out.remake_.insert_or_assign(entry.key, std::move(text)).second) {
                        OA4_LOG_INFO("mods", "{}: {} overrides an earlier mod's text", where.layer,
                                     log::untrusted(key, 128));
                    }
                    continue;
                }
                const std::uint32_t record =
                    slash == std::string::npos ? kNoIndex : parse_index(std::string_view(entry.key).substr(slash + 1));
                const std::string head = slash == std::string::npos ? std::string{} : entry.key.substr(0, slash);
                if (group.key == "fmt") {
                    const std::uint32_t window = parse_index(head);
                    if (window == kNoIndex || record == kNoIndex) {
                        out.reject(where, key, "key must be \"<window>/<record>\" with two numbers");
                        continue;
                    }
                    const bool fresh = out.fmt_.insert_or_assign({window, record}, std::move(text)).second;
                    if (!fresh) {
                        OA4_LOG_INFO("mods", "{}: {} overrides an earlier mod's text", where.layer,
                                     log::untrusted(key, 128));
                    }
                } else {
                    const std::string file = content::vfs_key(head);
                    if (!is_message_file(file) || record == kNoIndex) {
                        out.reject(where, key,
                                   "key must be \"<FILE>/<record>\" with FILE DIALH.TXT, DIALF.TXT or PNAME.TXT");
                        continue;
                    }
                    const bool fresh = out.messages_.insert_or_assign({file, record}, std::move(text)).second;
                    if (!fresh) {
                        OA4_LOG_INFO("mods", "{}: {} overrides an earlier mod's text", where.layer,
                                     log::untrusted(key, 128));
                    }
                }
            }
        }
    }
    if (out.size() > 0) {
        OA4_LOG_INFO("mods", "{} mod text(s) for language '{}'", out.size(), lang);
    }
    return out;
}

std::size_t ModTexts::apply(formats::A4Fmt& fmt) {
    std::vector<formats::FmtWindow> windows = fmt.windows();
    std::size_t applied = 0;
    for (const auto& [at, text] : fmt_) {
        const auto [w, r] = at;
        const std::string key = std::format("fmt/{}/{}", w, r);
        if (w >= windows.size() || r >= windows[w].records.size()) {
            reject(text, key,
                   std::format("A4.FMT has no record {} in window {} ({} windows{})", r, w, windows.size(),
                               w < windows.size() ? std::format(", {} records", windows[w].records.size()) : ""));
            continue;
        }
        formats::FmtRecord& rec = windows[w].records[r];
        const bool boxed = rec.kind == formats::FmtKind::button || rec.kind == formats::FmtKind::title;
        if (!boxed && rec.kind != formats::FmtKind::text) {
            reject(text, key, std::format("record type '{}' holds no text", rec.type));
            continue;
        }
        std::size_t limit = rec.text.size();
        if (boxed && rec.numbers.size() >= 3 && rec.numbers[2] > 0) {
            limit = std::max(limit, static_cast<std::size_t>(rec.numbers[2]) / 8);
        }
        if (text.game_text.size() > limit) {
            reject(
                text, key,
                std::format("\"{}\" has {} characters, the field holds {}", text.utf8, text.game_text.size(), limit));
            continue;
        }
        if (const std::size_t pos = rec.raw.rfind(rec.text); !rec.text.empty() && pos != std::string::npos) {
            rec.raw.replace(pos, rec.text.size(), text.game_text);
        }
        rec.text = text.game_text;
        ++applied;
    }
    if (applied > 0) {
        fmt = formats::A4Fmt(std::move(windows));
        OA4_LOG_INFO("mods", "A4.FMT: {} text(s) from mods", applied);
    }
    return applied;
}

std::size_t ModTexts::apply(std::string_view file, formats::MessageTable& table) {
    const std::string name = content::vfs_key(file);
    std::vector<formats::MessageRecord> records = table.records();
    const std::size_t limit = table.record_size() > 5 ? table.record_size() - 5 : 0;
    std::size_t applied = 0;
    for (const auto& [at, text] : messages_) {
        if (at.first != name) {
            continue;
        }
        const std::string key = std::format("messages/{}/{}", at.first, at.second);
        if (at.second >= records.size()) {
            reject(text, key, std::format("{} has {} records (0..{})", name, records.size(), records.size() - 1));
            continue;
        }
        if (text.game_text.size() > limit) {
            reject(text, key,
                   std::format("\"{}\" has {} characters, a record of {} holds {}", text.utf8, text.game_text.size(),
                               name, limit));
            continue;
        }
        records[at.second].text = text.game_text;
        ++applied;
    }
    if (applied > 0) {
        table = formats::MessageTable(table.record_size(), std::move(records));
        OA4_LOG_INFO("mods", "{}: {} text(s) from mods", name, applied);
    }
    return applied;
}

std::size_t ModTexts::check_messages(const EntryCheck& check) {
    std::size_t rejected = 0;
    for (auto it = messages_.begin(); it != messages_.end();) {
        const std::string key = std::format("{}/{}", it->first.first, it->first.second);
        if (auto reason = check(key, it->second)) {
            reject(it->second, "messages/" + key, std::move(*reason));
            it = messages_.erase(it);
            ++rejected;
        } else {
            ++it;
        }
    }
    return rejected;
}

std::size_t ModTexts::check_remake(const EntryCheck& check) {
    std::size_t rejected = 0;
    for (auto it = remake_.begin(); it != remake_.end();) {
        if (auto reason = check(it->first, it->second)) {
            reject(it->second, "remake/" + it->first, std::move(*reason));
            it = remake_.erase(it);
            ++rejected;
        } else {
            ++it;
        }
    }
    return rejected;
}

const ModText* ModTexts::mod_text(std::string_view mod_id, std::string_view key) const {
    const auto it = mod_.find({std::string(mod_id), std::string(key)});
    return it == mod_.end() ? nullptr : &it->second;
}

}  // namespace oa4::mods
