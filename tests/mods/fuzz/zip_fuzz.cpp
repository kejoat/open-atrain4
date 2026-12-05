// libFuzzer target: arbitrary bytes as a zip mod package must never crash, hang or exceed the limits; every rule
// violation must end as a rejected package with errors.
// Build: cmake -DOPENA4_BUILD_FUZZERS=ON with clang; run: fuzz_zip_package <corpus dir> (seed it with small zips, e.g.
// written by the tests in tests/mods/package_test.cpp).
#include <cstddef>
#include <cstdint>
#include <span>

#include "oa4/mods/package.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    // Small limits keep each run fast; the checks are the same as with the defaults.
    const oa4::mods::PackageOptions options{.limits = {.max_entries = 64,
                                                       .max_total_size = 1024 * 1024,
                                                       .max_file_size = 256 * 1024,
                                                       .max_ratio = 100,
                                                       .ratio_min_size = 4 * 1024},
                                            .originals = nullptr};
    const auto package = oa4::mods::read_zip_package(std::span(data, size), "fuzz.zip", options);
    // Invariants: an accepted package has a manifest, a hash and only files within the limits.
    if (package.ok()) {
        std::uint64_t total = 0;
        for (const auto& file : package.files) {
            if (file.size > options.limits.max_file_size || oa4::mods::check_package_path(file.path)) {
                __builtin_trap();
            }
            total += file.size;
        }
        if (total > options.limits.max_total_size || package.hash.size() != 64) {
            __builtin_trap();
        }
    }
    return 0;
}
