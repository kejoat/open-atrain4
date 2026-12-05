#include "oa4/content/drives.hpp"

#include <catch2/catch_test_macros.hpp>

TEST_CASE("optical drives: iso9660 and udf mounts from /proc/self/mounts", "[content][drives]") {
    const auto drives = oa4::content::parse_optical_mounts(
        "/dev/sda1 / ext4 rw,relatime 0 0\n"
        "/dev/sr0 /run/media/player/A4\\040NETWORKS iso9660 ro,nosuid 0 0\n"
        "/dev/sr1 /media/cdrom udf ro 0 0\n"
        "garbage\n");
    REQUIRE(drives.size() == 2);
    CHECK(drives[0].root.generic_string() == "/run/media/player/A4 NETWORKS");
    CHECK(drives[0].has_medium);
    CHECK(drives[1].root.generic_string() == "/media/cdrom");
}

TEST_CASE("optical drives: listing never throws", "[content][drives]") {
    CHECK_NOTHROW(static_cast<void>(oa4::content::optical_drives()));
}
