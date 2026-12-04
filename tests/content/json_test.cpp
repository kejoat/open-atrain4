#include "oa4/content/json.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstdint>

using oa4::content::JsonWriter;

TEST_CASE("JSON writer escapes and nests", "[content][json]") {
    CHECK(oa4::content::json_quote("a\"b\\c\n\x01") == R"("a\"b\\c\n\u0001")");
    JsonWriter w;
    w.begin_object().key("s").value("x").key("n").value(std::uint64_t{18446744073709551615ULL}).key("i").value(-3);
    w.key("b").value(true).key("z").null().key("d").value(1.5).key("a").begin_array().value(1).begin_object();
    w.end_object().begin_array().end_array().end_array().end_object();
    CHECK(w.str() == R"({"s":"x","n":18446744073709551615,"i":-3,"b":true,"z":null,"d":1.500,"a":[1,{},[]]})");
    JsonWriter p(true);
    p.begin_object().key("k").begin_array().value("v").end_array().end_object();
    CHECK(p.str() == "{\n  \"k\": [\n    \"v\"\n  ]\n}");
}
