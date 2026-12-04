#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "oa4/formats/byte_source.hpp"

namespace oa4::formats {

// `A4.FMT`: window layout script (docs/spec/formats/texts.md). A record starts with `@NNN,WWW,HHH,`, followed by
// lines `TYPE,field,field,...,`. Numbers are three ASCII digits; a text field ends at the next comma.
enum class FmtKind : std::uint8_t {
    button,         // A B C b c: x y w h text
    title,          // D d e E: x y w h text
    graphic_strip,  // I J: x y w h then more numbers (meaning unknown)
    corner_box,     // L l: x1 y1 x2 y2 colour extra
    hit_box,        // M: x y w h
    picture,        // P: x y n
    text,           // 0 1 5 6 7: x y text
    glyphs,         // 3 4: x y glyph string
    unknown,        // any other type letter: kept raw
};

struct FmtRecord {
    char type = 0;
    FmtKind kind = FmtKind::unknown;
    std::vector<std::int32_t> numbers;  // the numeric fields in file order (all numbers for graphic_strip)
    std::string text;                   // text/glyph field in game encoding (empty if the type has none)
    std::string raw;                    // the whole line without CR LF
    std::string problem;                // why a known record type could not be parsed (then kind = unknown)
    std::uint64_t offset = 0;           // file offset of the line
};

struct FmtWindow {
    std::uint32_t id = 0;
    std::uint32_t width = 0;  // pixels; 0 x 0 = empty window
    std::uint32_t height = 0;
    std::uint64_t offset = 0;  // file offset of the '@'
    std::vector<FmtRecord> records;
};

// Kind of a type letter (unknown for letters the spec does not list).
[[nodiscard]] FmtKind fmt_kind_of(char type) noexcept;

class A4Fmt {
public:
    explicit A4Fmt(std::vector<FmtWindow> windows) : windows_(std::move(windows)) {}
    [[nodiscard]] const std::vector<FmtWindow>& windows() const noexcept { return windows_; }
    // The original finds a window by its position index (the n-th '@'), not by id; throws FormatError when out of
    // range.
    [[nodiscard]] const FmtWindow& window(std::size_t index) const;
    [[nodiscard]] std::size_t record_count() const noexcept;

private:
    std::vector<FmtWindow> windows_;
};

// Throws FormatError (file, window index, byte offset, values) on a malformed header. A line of a known type whose
// fields do not parse (the German file has one) is kept as kind unknown with `problem` set and a logged warning, so
// one damaged line does not hide the rest. Bytes >= 0x80 are taken as lead bytes of 2-byte characters while scanning
// for '@' (the next byte is skipped), like the original's loader.
[[nodiscard]] A4Fmt read_a4fmt(const ByteSource& source);

// Fixed-size record tables: `DIAL*.TXT` (82 bytes per record) and `PNAME.TXT` (36 bytes). A record is two prefix
// digits, the text, a NUL and padding; the file may end with one 0x1A byte.
inline constexpr std::size_t kDialRecordSize = 82;
inline constexpr std::size_t kPnameRecordSize = 36;

struct MessageRecord {
    std::uint8_t prefix1 = 0;  // first digit (0..9)
    std::uint8_t prefix2 = 0;  // second digit; DIAL: the variant, PNAME: together with prefix1 the portrait number
    std::string text;          // game encoding, up to the NUL
    [[nodiscard]] unsigned prefix_number() const noexcept { return prefix1 * 10U + prefix2; }
};

class MessageTable {
public:
    MessageTable(std::size_t record_size, std::vector<MessageRecord> records)
        : record_size_(record_size), records_(std::move(records)) {}
    [[nodiscard]] std::size_t record_size() const noexcept { return record_size_; }
    [[nodiscard]] const std::vector<MessageRecord>& records() const noexcept { return records_; }
    // Throws FormatError when out of range.
    [[nodiscard]] const MessageRecord& at(std::size_t index) const;

private:
    std::size_t record_size_;
    std::vector<MessageRecord> records_;
};

// Throws FormatError (file, record index, byte offset) when the size is not N * record_size (+ optional 0x1A) or a
// prefix is not two digits.
[[nodiscard]] MessageTable read_message_table(const ByteSource& source, std::size_t record_size);

}  // namespace oa4::formats
