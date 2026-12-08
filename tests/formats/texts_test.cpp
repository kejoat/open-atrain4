#include "oa4/formats/texts.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <string>

#include "oa4/core/log.hpp"
#include "oa4/formats/error.hpp"

using Catch::Matchers::ContainsSubstring;
using namespace oa4::formats;

namespace {
using Bytes = std::vector<std::uint8_t>;

A4Fmt parse(const std::string& text) {
    return read_a4fmt(MemorySource("A4.FMT", Bytes(text.begin(), text.end())));
}

Bytes message_file(std::size_t record_size, const std::vector<std::string>& records, bool eof_byte) {
    Bytes b;
    for (const std::string& r : records) {
        Bytes rec(record_size, ' ');
        std::copy(r.begin(), r.end(), rec.begin());
        rec[r.size()] = 0;  // NUL after the text, padding follows
        rec[record_size - 2] = '\r';
        rec[record_size - 1] = '\n';
        b.insert(b.end(), rec.begin(), rec.end());
    }
    if (eof_byte) {
        b.push_back(0x1A);
    }
    return b;
}
}  // namespace

TEST_CASE("A4.FMT: windows, header numbers and typed records", "[formats][texts]") {
    const A4Fmt f = parse(
        "@000,272,230,\r\n"
        "D,008,009,256,013, TITLE,\r\n"
        "6,024,012, NEUES SPIEL,\r\n"
        "L,001,002,003,004,015,000,\r\n"
        "P,010,020,005,\r\n"
        "M,001,002,003,004,\r\n"
        "\r\n"
        "@001,000,000,\r\n"
        "\r\n");
    REQUIRE(f.windows().size() == 2);
    const FmtWindow& w = f.window(0);
    CHECK(w.id == 0);
    CHECK(w.width == 272);
    CHECK(w.height == 230);
    CHECK(w.offset == 0);
    REQUIRE(w.records.size() == 5);
    CHECK(w.records[0].kind == FmtKind::title);
    CHECK(w.records[0].numbers == std::vector<std::int32_t>{8, 9, 256, 13});
    CHECK(w.records[0].text == " TITLE");
    CHECK(w.records[1].kind == FmtKind::text);
    CHECK(w.records[1].numbers == std::vector<std::int32_t>{24, 12});
    CHECK(w.records[1].text == " NEUES SPIEL");
    CHECK(w.records[2].kind == FmtKind::corner_box);
    CHECK(w.records[2].numbers.size() == 6);
    CHECK(w.records[3].kind == FmtKind::picture);
    CHECK(w.records[3].numbers.back() == 5);
    CHECK(w.records[4].kind == FmtKind::hit_box);
    CHECK(w.records[4].text.empty());
    CHECK(f.window(1).records.empty());  // empty window
    CHECK(f.window(1).width == 0);
    CHECK(f.record_count() == 5);
    CHECK_THROWS_WITH(f.window(2), ContainsSubstring("window 2"));
}

TEST_CASE("A4.FMT: empty text field and graphic strips", "[formats][texts]") {
    const A4Fmt f = parse(
        "@000,100,100,\r\n"
        "D,008,009,256,013,,\r\n"
        "I,001,002,003,004,255,255,255,000,\r\n");
    const FmtWindow& w = f.window(0);
    REQUIRE(w.records.size() == 2);
    CHECK(w.records[0].text.empty());
    CHECK(w.records[1].kind == FmtKind::graphic_strip);
    CHECK(w.records[1].numbers.size() == 8);
}

TEST_CASE("A4.FMT: unknown types are kept raw", "[formats][texts]") {
    const A4Fmt f = parse(
        "@000,100,100,\r\n"
        "Z,001,002,\r\n"
        "9\r\n");
    const FmtWindow& w = f.window(0);
    REQUIRE(w.records.size() == 2);
    CHECK(w.records[0].kind == FmtKind::unknown);
    CHECK(w.records[0].type == 'Z');
    CHECK(w.records[0].raw == "Z,001,002,");
    CHECK(w.records[1].kind == FmtKind::unknown);
}

TEST_CASE("A4.FMT: bytes >= 0x80 hide the next byte while scanning for '@'", "[formats][texts]") {
    std::string t = "@000,100,100,\r\n3,001,002,\x80@,\r\n@001,010,010,\r\n";
    const A4Fmt f = parse(t);
    REQUIRE(f.windows().size() == 2);  // the '@' after 0x80 is not a record start
    REQUIRE(f.window(0).records.size() == 1);
    CHECK(f.window(0).records[0].kind == FmtKind::glyphs);
    CHECK(f.window(0).records[0].text == "\x80@");
    CHECK(f.window(1).id == 1);
}

TEST_CASE("A4.FMT: windows are addressed by position, ids are data", "[formats][texts]") {
    const A4Fmt f = parse("@005,010,010,\r\n@002,020,020,\r\n");
    CHECK(f.window(0).id == 5);
    CHECK(f.window(1).id == 2);
}

TEST_CASE("A4.FMT errors name file, window and offset", "[formats][texts]") {
    CHECK_THROWS_WITH(parse("@00,272,230,\r\n"), ContainsSubstring("A4.FMT") && ContainsSubstring("window 0"));
    CHECK_THROWS_WITH(parse("no records here"), ContainsSubstring("no '@'"));
}

TEST_CASE("A4.FMT: a damaged line of a known type is kept raw with the reason", "[formats][texts]") {
    const A4Fmt f = parse("@000,010,010,\r\n@001,010,010,\r\nD,008,9,256,013,,\r\n5,001,002, NO COMMA\r\n");
    const auto& records = f.window(1).records;
    REQUIRE(records.size() == 2);
    CHECK(records[0].kind == FmtKind::unknown);
    CHECK(records[0].type == 'D');
    CHECK_THAT(records[0].problem,
               ContainsSubstring("window 1") && ContainsSubstring("0x1e") && ContainsSubstring("field 2"));
    CHECK_THAT(records[1].problem, ContainsSubstring("terminating comma"));
}

TEST_CASE("fmt_kind_of covers the documented letters", "[formats][texts]") {
    for (const char c : std::string_view("ABCbc")) {
        CHECK(fmt_kind_of(c) == FmtKind::button);
    }
    for (const char c : std::string_view("DdeE")) {
        CHECK(fmt_kind_of(c) == FmtKind::title);
    }
    CHECK(fmt_kind_of('I') == FmtKind::graphic_strip);
    CHECK(fmt_kind_of('l') == FmtKind::corner_box);
    CHECK(fmt_kind_of('4') == FmtKind::glyphs);
    CHECK(fmt_kind_of('7') == FmtKind::text);
    CHECK(fmt_kind_of('x') == FmtKind::unknown);
}

TEST_CASE("DIAL records: prefix digits and NUL-terminated text", "[formats][texts]") {
    const Bytes b = message_file(kDialRecordSize, {"11GOOD NEWS", "00NO"}, true);
    const MessageTable t = read_message_table(MemorySource("DIALH.TXT", b), kDialRecordSize);
    REQUIRE(t.records().size() == 2);
    CHECK(t.at(0).prefix1 == 1);
    CHECK(t.at(0).prefix2 == 1);
    CHECK(t.at(0).text == "GOOD NEWS");
    CHECK(t.at(1).prefix_number() == 0);
    CHECK(t.at(1).text == "NO");
    CHECK_THROWS_WITH(t.at(2), ContainsSubstring("record 2"));
}

TEST_CASE("PNAME records: 36 bytes, portrait number", "[formats][texts]") {
    const Bytes b = message_file(kPnameRecordSize, {"22STATION MANAGER:", "05X:"}, true);
    const MessageTable t = read_message_table(MemorySource("PNAME.TXT", b), kPnameRecordSize);
    CHECK(t.at(0).prefix_number() == 22);
    CHECK(t.at(1).prefix_number() == 5);
    CHECK(t.at(1).text == "X:");
}

TEST_CASE("message table without the 0x1A byte is accepted; bad sizes are not", "[formats][texts]") {
    const Bytes ok = message_file(kPnameRecordSize, {"00A"}, false);
    CHECK(read_message_table(MemorySource("P.TXT", ok), kPnameRecordSize).records().size() == 1);
    Bytes bad = message_file(kPnameRecordSize, {"00A"}, true);
    bad.push_back('x');
    CHECK_THROWS_WITH(read_message_table(MemorySource("P.TXT", bad), kPnameRecordSize),
                      ContainsSubstring("P.TXT") && ContainsSubstring("record size"));
    Bytes wrong_end = message_file(kPnameRecordSize, {"00A"}, false);
    wrong_end.push_back('x');
    CHECK_THROWS_WITH(read_message_table(MemorySource("P.TXT", wrong_end), kPnameRecordSize),
                      ContainsSubstring("0x24") && ContainsSubstring("0x1a"));
}

TEST_CASE("message table prefix must be two digits", "[formats][texts]") {
    Bytes b = message_file(kPnameRecordSize, {"00A", "0XB"}, true);
    CHECK_THROWS_WITH(read_message_table(MemorySource("P.TXT", b), kPnameRecordSize),
                      ContainsSubstring("record 1") && ContainsSubstring("0x24"));
}

TEST_CASE("message record without NUL ends before the CR LF", "[formats][texts]") {
    Bytes rec(kPnameRecordSize, 'A');
    rec[0] = '0';
    rec[1] = '1';
    rec[kPnameRecordSize - 2] = '\r';
    rec[kPnameRecordSize - 1] = '\n';
    const MessageTable t = read_message_table(MemorySource("P.TXT", rec), kPnameRecordSize);
    CHECK(t.at(0).text.size() == kPnameRecordSize - 4);
}

TEST_CASE("A4.FMT: the last number of a graphic strip may lack its comma", "[formats][texts]") {
    const A4Fmt f = parse(
        "@000,100,100,\r\n"
        "I,001,002,003,004,255,000,102\r\n");
    REQUIRE(f.window(0).records.size() == 1);
    CHECK(f.window(0).records[0].numbers == std::vector<std::int32_t>{1, 2, 3, 4, 255, 0, 102});
}

namespace {
int formats_warnings() {
    int n = 0;
    for (const std::string& line : oa4::log::recent_lines()) {
        n += line.find(" WARN ") != std::string::npos && line.find("[formats]") != std::string::npos ? 1 : 0;
    }
    return n;
}
}  // namespace

TEST_CASE("A4.FMT: one damaged line of the original is no warning, several are (#251)", "[formats][texts][log]") {
    const std::string bad = "0,80,011,,\r\n";
    const int before = formats_warnings();
    const A4Fmt one = parse("@000,010,010,\r\n" + bad);
    CHECK(one.window(0).records.size() == 1);
    CHECK_FALSE(one.window(0).records[0].problem.empty());  // still kept raw with the reason
    CHECK(formats_warnings() == before);
    const A4Fmt many = parse("@000,010,010,\r\n" + bad + bad + bad);
    CHECK(many.window(0).records.size() == 3);
    CHECK(formats_warnings() == before + 1);
}
