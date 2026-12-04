#include "oa4/formats/disc_image.hpp"

#include <algorithm>
#include <utility>

#include "detail.hpp"

namespace oa4::formats {

namespace {

constexpr std::array<std::uint8_t, 12> kSync = {0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00};

// Offset of the 2048 user bytes inside one sector of this track.
std::uint32_t data_offset(TrackMode mode) {
    switch (mode) {
        case TrackMode::Mode1Cooked:
            return 0;
        case TrackMode::Mode1Raw:
            return 16;
        case TrackMode::Mode2Raw:
            return 24;
        case TrackMode::Audio:
            break;
    }
    return 0;
}

std::string describe(const std::string& image, const Track& t) {
    return image + ": track " + std::to_string(t.number);
}

}  // namespace

std::string_view to_string(TrackMode mode) noexcept {
    switch (mode) {
        case TrackMode::Mode1Cooked:
            return "MODE1/2048";
        case TrackMode::Mode1Raw:
            return "MODE1/2352";
        case TrackMode::Mode2Raw:
            return "MODE2/2352";
        case TrackMode::Audio:
            return "AUDIO";
    }
    return "?";
}

DiscImage::DiscImage(std::string name, std::vector<Track> tracks) : name_(std::move(name)), tracks_(std::move(tracks)) {
    if (tracks_.empty()) {
        detail::fail(name_, ": image has no tracks");
    }
    int prev_number = 0;
    std::uint32_t prev_end = 0;
    for (const Track& t : tracks_) {
        const std::string who = describe(name_, t);
        if (t.number < 1 || t.number > 99 || t.number <= prev_number) {
            detail::fail(who, ": track number must be 1..99 and ascending (previous track ", prev_number, ")");
        }
        if (t.length == 0) {
            detail::fail(who, ": track has length 0");
        }
        if (t.start_lba < prev_end) {
            detail::fail(who, ": starts at LBA ", t.start_lba, " but the previous track ends at LBA ", prev_end);
        }
        if (!t.source) {
            detail::fail(who, ": no data source");
        }
        const bool size_ok = t.mode == TrackMode::Mode1Cooked ? t.sector_size == kUserSectorSize
                                                              : (t.sector_size == kRawSectorSize ||
                                                                 t.sector_size == kRawSectorSize + kSubchannelSize);
        if (!size_ok) {
            detail::fail(who, ": sector size ", t.sector_size, " does not fit mode ", to_string(t.mode));
        }
        const std::uint64_t end_offset = t.file_offset + static_cast<std::uint64_t>(t.length) * t.sector_size;
        if (end_offset > t.source->size()) {
            detail::fail(who, ": needs ", end_offset, " bytes (offset ", detail::hex(t.file_offset), " + ", t.length,
                         " sectors of ", t.sector_size, ") but ", t.source->name(), " has only ", t.source->size(),
                         " bytes");
        }
        prev_number = t.number;
        prev_end = t.end_lba();
    }
}

const Track* DiscImage::find_track(int number) const noexcept {
    const auto it = std::ranges::find(tracks_, number, &Track::number);
    return it == tracks_.end() ? nullptr : &*it;
}

const Track* DiscImage::find_track_at(std::uint32_t lba) const noexcept {
    for (const Track& t : tracks_) {
        if (lba >= t.start_lba && lba < t.end_lba()) {
            return &t;
        }
    }
    return nullptr;
}

const Track* DiscImage::first_data_track() const noexcept {
    const auto it = std::ranges::find_if(tracks_, [](const Track& t) { return !t.is_audio(); });
    return it == tracks_.end() ? nullptr : &*it;
}

void DiscImage::read_data_sector(std::uint32_t lba, std::span<std::uint8_t, kUserSectorSize> out) const {
    const Track* t = find_track_at(lba);
    if (t == nullptr) {
        detail::fail(name_, ": LBA ", lba, " is not inside any track (disc has ", total_sectors(), " sectors)");
    }
    if (t->is_audio()) {
        detail::fail(name_, ": LBA ", lba, " is in audio track ", t->number, ", not a data sector");
    }
    const std::uint64_t base = t->file_offset + static_cast<std::uint64_t>(lba - t->start_lba) * t->sector_size;
    if (t->mode == TrackMode::Mode1Cooked) {
        t->source->read(base, out);
        return;
    }
    std::array<std::uint8_t, 32> head{};  // sync(12) + header(4) + subheader(8) + slack
    t->source->read(base, head);
    if (!std::equal(kSync.begin(), kSync.end(), head.begin())) {
        detail::fail(t->source->name(), ": sector LBA ", lba, " (offset ", detail::hex(base),
                     "): sync pattern missing (first bytes ", static_cast<unsigned>(head[0]), " ",
                     static_cast<unsigned>(head[1]), " ... ", static_cast<unsigned>(head[11]), ")");
    }
    const unsigned mode_byte = head[15];
    const unsigned expected = t->mode == TrackMode::Mode1Raw ? 1U : 2U;
    if (mode_byte != expected) {
        detail::fail(t->source->name(), ": sector LBA ", lba, " (offset ", detail::hex(base + 15),
                     "): header mode byte is ", mode_byte, " but track ", t->number, " is ", to_string(t->mode));
    }
    if (t->mode == TrackMode::Mode2Raw && (head[18] & 0x20U) != 0) {
        detail::fail(t->source->name(), ": sector LBA ", lba, " (offset ", detail::hex(base + 18),
                     "): MODE2 Form 2 sector (submode ", detail::hex(head[18]), "), no 2048-byte user data");
    }
    t->source->read(base + data_offset(t->mode), out);
}

std::array<std::uint8_t, kUserSectorSize> DiscImage::read_data_sector(std::uint32_t lba) const {
    std::array<std::uint8_t, kUserSectorSize> out{};
    read_data_sector(lba, out);
    return out;
}

std::vector<std::uint8_t> DiscImage::read_audio(int track_number, std::uint32_t first_sector,
                                                std::uint32_t count) const {
    const Track* t = find_track(track_number);
    if (t == nullptr) {
        detail::fail(name_, ": no track ", track_number);
    }
    if (!t->is_audio()) {
        detail::fail(name_, ": track ", track_number, " is ", to_string(t->mode), ", not audio");
    }
    if (first_sector > t->length || count > t->length - first_sector) {
        detail::fail(name_, ": audio read of ", count, " sectors at sector ", first_sector, " exceeds track ",
                     track_number, " (", t->length, " sectors)");
    }
    const std::uint64_t base = t->file_offset + static_cast<std::uint64_t>(first_sector) * t->sector_size;
    if (t->sector_size == kRawSectorSize) {
        return t->source->read_vector(base, static_cast<std::size_t>(count) * kRawSectorSize);
    }
    std::vector<std::uint8_t> out(static_cast<std::size_t>(count) * kRawSectorSize);  // strip the subchannel
    for (std::uint32_t i = 0; i < count; ++i) {
        const std::span<std::uint8_t> dst(out.data() + static_cast<std::size_t>(i) * kRawSectorSize, kRawSectorSize);
        t->source->read(base + static_cast<std::uint64_t>(i) * t->sector_size, dst);
    }
    return out;
}

}  // namespace oa4::formats
