#include "oa4/editor/journal.hpp"

#include <format>

#include "oa4/core/log.hpp"
#include "oa4/editor/document.hpp"
#include "oa4/formats/error.hpp"

namespace oa4::editor {
namespace {

std::string_view op_name(JournalOp op) noexcept {
    switch (op) {
        case JournalOp::begin:
            return "begin";
        case JournalOp::command:
            return "cmd";
        case JournalOp::commit:
            return "commit";
        case JournalOp::rollback:
            return "rollback";
        case JournalOp::undo:
            return "undo";
        case JournalOp::redo:
            return "redo";
    }
    return "?";
}

save::Json entry_json(const JournalEntry& e) {
    save::Json j = save::Json::object();
    j.set("op", save::Json::string(std::string{op_name(e.op)}));
    if (e.op == JournalOp::begin) {
        j.set("label", save::Json::string(e.label));
    } else if (e.op == JournalOp::command) {
        const save::Json c = to_json(e.command);
        for (std::size_t i = 0; i < c.keys().size(); ++i) {
            j.set(c.keys()[i], c.items()[i]);
        }
    }
    return j;
}

}  // namespace

std::string to_string(const JournalEntry& e) {
    switch (e.op) {
        case JournalOp::begin:
            return std::format("begin \"{}\"", e.label);
        case JournalOp::command:
            return to_string(e.command);
        default:
            return std::string{op_name(e.op)};
    }
}

std::string Journal::to_jsonl() const {
    save::Json head = save::Json::object();
    head.set("format", save::Json::string(std::string{kJournalFormat}));
    head.set("version", save::Json::number(kJournalVersion));
    head.set("base", save::Json::string(base_));
    std::string out = head.dump(false) + '\n';
    for (const JournalEntry& e : entries_) {
        out += entry_json(e).dump(false);
        out += '\n';
    }
    return out;
}

Journal Journal::from_jsonl(std::string_view text) {
    Journal out;
    std::size_t line_no = 0;
    bool header = false;
    while (!text.empty()) {
        const std::size_t nl = text.find('\n');
        std::string_view line = text.substr(0, nl);
        text = nl == std::string_view::npos ? std::string_view{} : text.substr(nl + 1);
        ++line_no;
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        if (line.empty()) {
            continue;
        }
        save::Json j;
        try {
            j = save::Json::parse(line);
        } catch (const formats::FormatError& e) {
            throw formats::FormatError(std::format("journal line {}: {}", line_no, e.what()));
        }
        if (!j.is_object()) {
            throw formats::FormatError(std::format("journal line {}: not an object", line_no));
        }
        if (!header) {
            const save::Json* format = j.find("format");
            const save::Json* version = j.find("version");
            if (format == nullptr || format->as_string() != kJournalFormat) {
                throw formats::FormatError(std::format("journal line {}: not an {} header", line_no, kJournalFormat));
            }
            if (version == nullptr || version->as_int(0) != kJournalVersion) {
                throw formats::FormatError(std::format("journal line {}: version {} is not supported (only {})",
                                                       line_no, version != nullptr ? version->as_string() : "none",
                                                       kJournalVersion));
            }
            if (const save::Json* base = j.find("base")) {
                out.base_ = base->as_string();
            }
            header = true;
            continue;
        }
        const save::Json* op = j.find("op");
        if (op == nullptr || op->kind() != save::Json::Kind::string) {
            throw formats::FormatError(std::format("journal line {}: 'op' is missing", line_no));
        }
        JournalEntry e;
        const std::string& o = op->as_string();
        if (o == "begin") {
            e.op = JournalOp::begin;
            if (const save::Json* label = j.find("label")) {
                e.label = label->as_string();
            }
        } else if (o == "cmd") {
            e.op = JournalOp::command;
            save::Json c = save::Json::object();
            for (std::size_t i = 0; i < j.keys().size(); ++i) {
                if (j.keys()[i] != "op") {
                    c.set(j.keys()[i], j.items()[i]);
                }
            }
            std::string error;
            auto command = from_json(c, error);
            if (!command) {
                throw formats::FormatError(std::format("journal line {}: {}", line_no, error));
            }
            e.command = std::move(*command);
        } else if (o == "commit") {
            e.op = JournalOp::commit;
        } else if (o == "rollback") {
            e.op = JournalOp::rollback;
        } else if (o == "undo") {
            e.op = JournalOp::undo;
        } else if (o == "redo") {
            e.op = JournalOp::redo;
        } else {
            throw formats::FormatError(std::format("journal line {}: unknown op '{}'", line_no, o));
        }
        out.entries_.push_back(std::move(e));
    }
    if (!header) {
        throw formats::FormatError("journal: no header line");
    }
    return out;
}

std::vector<std::string> Journal::tail(std::size_t n) const {
    std::vector<std::string> out;
    const std::size_t first = entries_.size() > n ? entries_.size() - n : 0;
    for (std::size_t i = first; i < entries_.size(); ++i) {
        out.push_back(to_string(entries_[i]));
    }
    return out;
}

bool replay(Document& doc, std::span<const JournalEntry> entries, std::string* error) {
    OA4_LOG_SCOPE("editor_replay", "entries={} hash={}", entries.size(), doc.state_hash());
    const auto fail = [&](std::size_t i, std::string_view why) {
        const std::string msg = std::format("journal entry {} ({}): {}", i, to_string(entries[i]), why);
        OA4_LOG_ERROR("editor", "replay stopped: {}", msg);
        if (error != nullptr) {
            *error = msg;
        }
        return false;
    };
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const JournalEntry& e = entries[i];
        switch (e.op) {
            case JournalOp::begin:
                doc.begin(e.label);
                break;
            case JournalOp::command:
                (void)doc.execute(e.command);  // refusals replay as refusals
                break;
            case JournalOp::commit:
                if (!doc.commit()) {
                    return fail(i, "commit without a transaction");
                }
                break;
            case JournalOp::rollback:
                if (!doc.rollback()) {
                    return fail(i, "rollback without a transaction");
                }
                break;
            case JournalOp::undo:
                if (!doc.undo()) {
                    return fail(i, "nothing to undo");
                }
                break;
            case JournalOp::redo:
                if (!doc.redo()) {
                    return fail(i, "nothing to redo");
                }
                break;
        }
    }
    OA4_LOG_DEBUG("editor", "replayed {} journal entries: hash {}", entries.size(), doc.state_hash());
    return true;
}

}  // namespace oa4::editor
