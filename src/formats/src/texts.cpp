#include "oa4/formats/texts.hpp"

#include <algorithm>
#include <string_view>

#include "detail.hpp"
#include "oa4/core/log.hpp"

namespace oa4::formats {

namespace {

constexpr std::uint8_t kCtrlZ = 0x1A;

bool is_digit(std::uint8_t c) noexcept {
    return c >= '0' && c <= '9';
}

// Reads exactly three digits at `pos` followed by ','; advances past the comma. Returns false on any deviation.
bool read_number3(std::string_view s, std::size_t& pos, std::int32_t& value) {
    if (pos + 4 > s.size() || s[pos + 3] != ',') {
        return false;
    }
    std::int32_t v = 0;
    for (std::size_t i = 0; i < 3; ++i) {
        const auto c = static_cast<std::uint8_t>(s[pos + i]);
        if (!is_digit(c)) {
            return false;
        }
        v = v * 10 + (c - '0');
    }
    value = v;
    pos += 4;
    return true;
}

// Number of leading numeric fields before the text field, by kind (-1 = all remaining fields are numbers).
int leading_numbers(FmtKind kind) noexcept {
    switch (kind) {
        case FmtKind::button:
        case FmtKind::title:
        case FmtKind::hit_box:
            return 4;
        case FmtKind::corner_box:
            return 6;
        case FmtKind::picture:
            return 3;
        case FmtKind::text:
        case FmtKind::glyphs:
            return 2;
        case FmtKind::graphic_strip:
            return -1;
        case FmtKind::unknown:
            break;
    }
    return 0;
}

bool has_text(FmtKind kind) noexcept {
    return kind == FmtKind::button || kind == FmtKind::title || kind == FmtKind::text || kind == FmtKind::glyphs;
}

[[noreturn]] void line_error(const ByteSource& src, std::size_t window_index, std::uint64_t offset,
                             const std::string& line, const char* why) {
    detail::fail(src.name(), ": window ", window_index, ", line at offset ", detail::hex(offset), ": ", why, " in '",
                 line, "'");
}

FmtRecord parse_line(const ByteSource& src, std::size_t window_index, std::uint64_t offset, std::string_view line) {
    FmtRecord rec;
    rec.raw = std::string(line);
    rec.offset = offset;
    rec.type = line.empty() ? '\0' : line[0];
    rec.kind = (line.size() >= 2 && line[1] == ',') ? fmt_kind_of(rec.type) : FmtKind::unknown;
    if (rec.kind == FmtKind::unknown) {
        return rec;
    }
    std::size_t pos = 2;
    const int lead = leading_numbers(rec.kind);
    std::int32_t value = 0;
    if (lead < 0) {
        while (pos < line.size()) {
            // The last number of a strip may lack its comma (seen in the German file, window 47).
            if (line.size() - pos == 3 &&
                std::ranges::all_of(line.substr(pos), [](char c) { return is_digit(static_cast<std::uint8_t>(c)); })) {
                rec.numbers.push_back(std::stoi(std::string(line.substr(pos))));
                break;
            }
            if (!read_number3(line, pos, value)) {
                line_error(src, window_index, offset, rec.raw, "expected a 3-digit number followed by a comma");
            }
            rec.numbers.push_back(value);
        }
        return rec;
    }
    for (int i = 0; i < lead; ++i) {
        if (!read_number3(line, pos, value)) {
            line_error(src, window_index, offset, rec.raw,
                       ("field " + std::to_string(i + 1) + " is not a 3-digit number followed by a comma").c_str());
        }
        rec.numbers.push_back(value);
    }
    if (has_text(rec.kind)) {
        const auto comma = line.find(',', pos);
        if (comma == std::string_view::npos) {
            line_error(src, window_index, offset, rec.raw, "text field has no terminating comma");
        }
        rec.text = std::string(line.substr(pos, comma - pos));
    }
    return rec;
}

// Damaged lines of the original files themselves (one is known in the German CD's window 83) stay below this.
constexpr std::size_t kToleratedDamagedLines = 2;

}  // namespace

FmtKind fmt_kind_of(char type) noexcept {
    switch (type) {
        case 'A':
        case 'B':
        case 'C':
        case 'b':
        case 'c':
            return FmtKind::button;
        case 'D':
        case 'd':
        case 'e':
        case 'E':
            return FmtKind::title;
        case 'I':
        case 'J':
            return FmtKind::graphic_strip;
        case 'L':
        case 'l':
            return FmtKind::corner_box;
        case 'M':
            return FmtKind::hit_box;
        case 'P':
            return FmtKind::picture;
        case '0':
        case '1':
        case '5':
        case '6':
        case '7':
            return FmtKind::text;
        case '3':
        case '4':
            return FmtKind::glyphs;
        default:
            break;
    }
    return FmtKind::unknown;
}

const FmtWindow& A4Fmt::window(std::size_t index) const {
    if (index >= windows_.size()) {
        detail::fail("A4.FMT window ", index, " requested but the file has ", windows_.size(), " windows");
    }
    return windows_[index];
}

std::size_t A4Fmt::record_count() const noexcept {
    std::size_t n = 0;
    for (const FmtWindow& w : windows_) {
        n += w.records.size();
    }
    return n;
}

A4Fmt read_a4fmt(const ByteSource& source) {
    OA4_LOG_SCOPE("read_a4fmt", "file={} size={}", source.name(), source.size());
    const auto bytes = source.read_vector(0, static_cast<std::size_t>(source.size()));
    const std::string_view data(reinterpret_cast<const char*>(bytes.data()), bytes.size());

    // Record starts: every '@'; a byte >= 0x80 hides the byte after it (Shift-JIS leftover of the original).
    std::vector<std::size_t> starts;
    for (std::size_t i = 0; i < data.size(); ++i) {
        const auto c = static_cast<std::uint8_t>(data[i]);
        if (c >= 0x80) {
            ++i;
        } else if (c == '@') {
            starts.push_back(i);
        }
    }
    if (starts.empty()) {
        detail::fail(source.name(), ": no '@' record found in ", source.size(), " bytes");
    }

    std::vector<FmtWindow> windows;
    windows.reserve(starts.size());
    std::size_t damaged = 0;
    std::string first_problem;
    for (std::size_t w = 0; w < starts.size(); ++w) {
        const std::size_t begin = starts[w];
        const std::size_t end = (w + 1 < starts.size()) ? starts[w + 1] : data.size();
        const std::string_view record = data.substr(begin, end - begin);
        FmtWindow win;
        win.offset = begin;
        // Header "@NNN,WWW,HHH," ; read_number3 consumes the comma after each number.
        std::size_t pos = 1;
        std::int32_t id = 0;
        std::int32_t width = 0;
        std::int32_t height = 0;
        if (!read_number3(record, pos, id) || !read_number3(record, pos, width) || !read_number3(record, pos, height)) {
            detail::fail(source.name(), ": window ", w, " at offset ", detail::hex(begin),
                         ": header is not '@NNN,WWW,HHH,' (found '",
                         record.substr(0, std::min<std::size_t>(16, record.size())), "')");
        }
        win.id = static_cast<std::uint32_t>(id);
        win.width = static_cast<std::uint32_t>(width);
        win.height = static_cast<std::uint32_t>(height);
        // Lines after the header.
        std::size_t line_start = pos;
        while (line_start < record.size()) {
            std::size_t line_end = record.find('\n', line_start);
            const bool last = line_end == std::string_view::npos;
            if (last) {
                line_end = record.size();
            }
            std::string_view line = record.substr(line_start, line_end - line_start);
            while (!line.empty() && (line.back() == '\r' || static_cast<std::uint8_t>(line.back()) == kCtrlZ)) {
                line.remove_suffix(1);
            }
            while (!line.empty() && (line.front() == '\r' || static_cast<std::uint8_t>(line.front()) == kCtrlZ)) {
                line.remove_prefix(1);
            }
            if (!line.empty()) {
                const std::uint64_t at = begin + line_start;
                try {
                    win.records.push_back(parse_line(source, w, at, line));
                } catch (const FormatError& e) {
                    // A damaged line must not make the whole layout unusable: keep it raw and say why.
                    FmtRecord bad;
                    bad.type = line.empty() ? '\0' : line[0];
                    bad.raw = std::string(line);
                    bad.offset = at;
                    bad.problem = e.what();
                    // The German CD's own file has one such line (window 83): not worth a warning at every start,
                    // only a file with several is reported (below).
                    OA4_LOG_DEBUG("formats", "{}", bad.problem);
                    if (damaged++ == 0) {
                        first_problem = bad.problem;
                    }
                    win.records.push_back(std::move(bad));
                }
                if (win.records.back().kind == FmtKind::unknown) {
                    OA4_LOG_DEBUG("formats", "{}: window {} offset {:#x}: unknown record type '{}' kept raw",
                                  source.name(), w, at, win.records.back().type);
                }
            }
            line_start = last ? record.size() : line_end + 1;
        }
        windows.push_back(std::move(win));
    }
    if (damaged > kToleratedDamagedLines) {
        OA4_LOG_WARN("formats", "{}: {} damaged lines kept raw, the first: {}", source.name(), damaged, first_problem);
    }
    return A4Fmt(std::move(windows));
}

const MessageRecord& MessageTable::at(std::size_t index) const {
    if (index >= records_.size()) {
        detail::fail("message record ", index, " requested but the table has ", records_.size(), " records");
    }
    return records_[index];
}

MessageTable read_message_table(const ByteSource& source, std::size_t record_size) {
    OA4_LOG_SCOPE("read_message_table", "file={} size={} record_size={}", source.name(), source.size(), record_size);
    if (record_size < 5) {
        detail::fail(source.name(), ": record size ", record_size, " is too small");
    }
    const std::uint64_t size = source.size();
    const std::uint64_t count = size / record_size;
    const std::uint64_t rest = size % record_size;
    if (count == 0 || rest > 1) {
        detail::fail(source.name(), ": size ", size, " is not a multiple of the record size ", record_size,
                     " (plus an optional end-of-file byte): ", count, " records, ", rest, " bytes left");
    }
    const auto bytes = source.read_vector(0, static_cast<std::size_t>(size));
    if (rest == 1 && bytes.back() != kCtrlZ) {
        detail::fail(source.name(), ": the byte after the last record at offset ", detail::hex(size - 1), " is ",
                     detail::hex(bytes.back()), ", expected 0x1a");
    }
    std::vector<MessageRecord> records;
    records.reserve(static_cast<std::size_t>(count));
    for (std::size_t i = 0; i < count; ++i) {
        const std::size_t at = i * record_size;
        const std::uint8_t d1 = bytes[at];
        const std::uint8_t d2 = bytes[at + 1];
        if (!is_digit(d1) || !is_digit(d2)) {
            detail::fail(source.name(), ": record ", i, " at offset ", detail::hex(at), ": prefix bytes ",
                         detail::hex(d1), " ", detail::hex(d2), " are not two digits");
        }
        MessageRecord rec;
        rec.prefix1 = static_cast<std::uint8_t>(d1 - '0');
        rec.prefix2 = static_cast<std::uint8_t>(d2 - '0');
        // Text runs to the NUL; the last two bytes of a record are CR LF, so a record without NUL ends there.
        const auto* first = bytes.data() + at + 2;
        const auto* limit = bytes.data() + at + record_size - 2;
        const auto* nul = std::find(first, limit, std::uint8_t{0});
        if (nul == limit) {
            OA4_LOG_DEBUG("formats", "{}: record {} at offset {:#x} has no NUL; text taken up to the CR LF",
                          source.name(), i, at);
        }
        rec.text.assign(reinterpret_cast<const char*>(first), static_cast<std::size_t>(nul - first));
        records.push_back(std::move(rec));
    }
    return MessageTable(record_size, std::move(records));
}

}  // namespace oa4::formats
