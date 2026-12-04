#include "oa4/core/sha256.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

// Test vectors from FIPS 180-4 / NIST CSRC "SHA256.pdf" examples and the NIST long-message vector.
TEST_CASE("SHA-256 FIPS 180-4 vectors", "[core][sha256]") {
    CHECK(oa4::sha256_hex(std::string_view{}) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(oa4::sha256_hex("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(oa4::sha256_hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") ==
          "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    CHECK(
        oa4::sha256_hex("abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmnoijklmnopjklmnopqklmnopqrlmnopq"
                        "rsmnopqrstnopqrstu") == "cf5b16a778af8380036ce59e7b0492370b249b11e8f07a51afac45037afee9d1");
    // One million 'a', fed in odd-sized chunks to exercise the block buffer.
    oa4::Sha256 h;
    const std::string chunk(997, 'a');
    std::size_t left = 1'000'000;
    while (left > 0) {
        const std::size_t n = std::min(left, chunk.size());
        h.update(std::string_view{chunk}.substr(0, n));
        left -= n;
    }
    CHECK(h.size() == 1'000'000);
    CHECK(oa4::to_hex(h.finish()) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}

TEST_CASE("SHA-256 streaming equals one-shot at every split and padding boundary", "[core][sha256]") {
    std::vector<std::uint8_t> data(200);
    for (std::size_t i = 0; i < data.size(); ++i) {
        data[i] = static_cast<std::uint8_t>(i * 31U + 7U);
    }
    for (const std::size_t len : {0U, 1U, 55U, 56U, 63U, 64U, 65U, 119U, 120U, 128U, 200U}) {
        const std::span<const std::uint8_t> msg(data.data(), len);
        const std::string expected = oa4::sha256_hex(msg);
        for (std::size_t split = 0; split <= len; split += 7) {
            oa4::Sha256 h;
            h.update(msg.subspan(0, split));
            h.update(msg.subspan(split));
            INFO("len " << len << " split " << split);
            CHECK(oa4::to_hex(h.finish()) == expected);
        }
    }
    oa4::Sha256 reused;
    reused.update("abc");
    static_cast<void>(reused.finish());  // finish() resets: the next message starts fresh
    reused.update("abc");
    CHECK(oa4::to_hex(reused.finish()) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
}
