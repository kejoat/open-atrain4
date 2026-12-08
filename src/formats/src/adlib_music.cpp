#include "oa4/formats/adlib_music.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "bytes.hpp"
#include "detail.hpp"

namespace oa4::formats {

namespace {

constexpr std::size_t kHeaderSize = 0x3E;
constexpr std::size_t kOffsetsAt = 0x08;
constexpr std::size_t kInstrumentTableAt = 0x34;
constexpr std::size_t kBdFlagsAt = 0x3C;
constexpr std::size_t kInstrumentSize = 13;

// Operator offsets of the voices: low byte = modulator (the only operator of a rhythm voice), high byte = carrier
// (0xFF = single operator). Tables of the driver at 0x41D (melodic file) and 0x435 (rhythm file).
constexpr std::array<std::uint16_t, kAdlibTracks> kMelodicOps{0x0300, 0x0401, 0x0502, 0x0B08, 0x0C09, 0x0D0A,
                                                              0x1310, 0x1411, 0x1512, 0xFFFF, 0xFFFF};
constexpr std::array<std::uint16_t, kAdlibTracks> kRhythmOps{0x0300, 0x0401, 0x0502, 0x0B08, 0x0C09, 0x0D0A,
                                                             0x1310, 0xFF14, 0xFF12, 0xFF15, 0xFF11};
// Rhythm register bits of voices 6..10 (driver table at 0x6E5): BD, SD, TOM, CYM, HH.
constexpr std::array<std::uint8_t, 5> kRhythmBits{0x10, 0x08, 0x04, 0x02, 0x01};

// Channel number written to register 0xC0 for a modulator operator offset (0xFF: none; driver table at 0x6CF).
constexpr std::uint8_t feedback_channel(std::uint8_t op) noexcept {
    switch (op) {
        case 0x00:
            return 0;
        case 0x01:
            return 1;
        case 0x02:
            return 2;
        case 0x08:
            return 3;
        case 0x09:
            return 4;
        case 0x0A:
            return 5;
        case 0x10:
            return 6;
        case 0x11:
            return 7;
        case 0x12:
            return 8;
        default:
            return 0xFF;
    }
}

// F-numbers of the twelve notes at the exact pitch (block 0, driver table at 0x463 + 50 * n, first entry) and the
// following octave's C. The driver has 25 entries per note for the fine pitch; the music files never use them
// (the fine pitch event is always 0), so the other entries are interpolated here.
constexpr std::array<int, 13> kNoteFnum{343, 364, 385, 408, 433, 459, 486, 515, 546, 579, 614, 650, 689};

int fnum_for(int note, int fine) {
    // Linear position in 25 steps per semitone; negative fine values reach into the semitone below.
    const int pos = std::clamp(note * 25 + fine, 0, 12 * 25 - 1);
    const int row = pos / 25;
    const int k = pos % 25;
    const int a = kNoteFnum[static_cast<std::size_t>(row)];
    const int b = kNoteFnum[static_cast<std::size_t>(row) + 1];
    return a + ((b - a) * k + 12) / 25;
}

}  // namespace

// --- parser -------------------------------------------------------------------------------------------------------

std::vector<AdlibEvent> AdlibSong::events(int track) const {
    if (!has_track(track)) {
        detail::fail(name, ": track ", track, " does not exist");
    }
    std::vector<AdlibEvent> out;
    std::size_t p = track_offset[static_cast<std::size_t>(track)];
    const std::size_t end = track_end[static_cast<std::size_t>(track)];
    while (p < end) {
        AdlibEvent e;
        e.op = data[p] & 0x7FU;
        e.yield = (data[p] & 0x80U) != 0;
        if (e.op == adlib_op::end) {
            out.push_back(e);
            break;
        }
        if (p + 1 >= end) {
            detail::fail(name, ": track ", track, " ends inside an event at ", detail::hex(p));
        }
        e.param = data[p + 1];
        p += 2;
        if (e.op == adlib_op::wait) {
            if (p >= end) {
                detail::fail(name, ": track ", track, " ends inside a wait event at ", detail::hex(p - 2));
            }
            e.wait = static_cast<std::uint16_t>(e.param | (data[p] << 8U));
            ++p;
        }
        out.push_back(e);
    }
    return out;
}

std::uint64_t AdlibSong::track_ticks(int track) const {
    std::uint64_t sum = 0;
    for (const AdlibEvent& e : events(track)) {
        if (e.op == adlib_op::wait) {
            sum += e.wait;
        }
    }
    return sum;
}

std::uint64_t AdlibSong::duration_ticks() const {
    std::uint64_t longest = 0;
    for (int t = 0; t < kAdlibTracks; ++t) {
        if (has_track(t)) {
            longest = std::max(longest, track_ticks(t));
        }
    }
    return longest;
}

AdlibSong parse_adlib_music(std::span<const std::uint8_t> data, const std::string& name) {
    using detail::fail;
    using detail::hex;
    if (data.size() < kHeaderSize) {
        fail(name, ": ", data.size(), " bytes are too short for an ADLM header (", kHeaderSize, " needed)");
    }
    if (std::memcmp(data.data(), "ADLM", 4) != 0) {
        fail(name, ": missing 'ADLM' signature (found ", hex(detail::le16(data, 0)), " ", hex(detail::le16(data, 2)),
             ")");
    }
    AdlibSong song;
    song.name = name;
    song.data.assign(data.begin(), data.end());
    song.bd_flags = data[kBdFlagsAt];
    song.melodic_only = data[kBdFlagsAt + 1] != 0;

    std::uint32_t first_track = 0xFFFFFFFFU;
    for (std::size_t i = 0; i < kAdlibTracks; ++i) {
        const std::size_t at = kOffsetsAt + 4 * i;
        const std::uint32_t off = static_cast<std::uint32_t>(detail::le16(data, at)) |
                                  (static_cast<std::uint32_t>(detail::le16(data, at + 2)) << 16U);
        if (off == 0) {
            continue;
        }
        if (off < kHeaderSize || off >= data.size()) {
            fail(name, ": track ", i, " starts at ", hex(off), ", outside the file (", hex(kHeaderSize), "..",
                 hex(data.size()), ")");
        }
        song.track_offset[i] = off;
        first_track = std::min(first_track, off);
    }
    if (first_track == 0xFFFFFFFFU) {
        fail(name, ": the file has no track");
    }
    const std::size_t inst_at = detail::le16(data, kInstrumentTableAt);
    if (inst_at < kHeaderSize || inst_at > first_track) {
        fail(name, ": instrument table at ", hex(inst_at), " is not between the header and the first track (",
             hex(first_track), ")");
    }
    const std::size_t count = (first_track - inst_at) / kInstrumentSize;
    song.instruments.resize(count);
    for (std::size_t i = 0; i < count; ++i) {
        std::copy_n(data.begin() + static_cast<std::ptrdiff_t>(inst_at + i * kInstrumentSize), kInstrumentSize,
                    song.instruments[i].bytes.begin());
    }

    // Find the end of every track by walking its events.
    for (std::size_t t = 0; t < kAdlibTracks; ++t) {
        if (song.track_offset[t] == 0) {
            continue;
        }
        std::size_t p = song.track_offset[t];
        bool ended = false;
        while (p < data.size()) {
            const std::uint8_t op = data[p] & 0x7FU;
            if (op == adlib_op::end) {
                ++p;
                ended = true;
                break;
            }
            p += op == adlib_op::wait ? 3 : 2;
        }
        if (!ended || p > data.size()) {
            fail(name, ": track ", t, " at ", hex(song.track_offset[t]),
                 " has no end event before the end of the file");
        }
        song.track_end[t] = static_cast<std::uint32_t>(p);
    }
    return song;
}

// --- sequencer (port of ADLIBM.COM) ---------------------------------------------------------------------------------

AdlibSequencer::AdlibSequencer(const AdlibSong& song, bool loop) : song_(song), loop_(loop) {}

bool AdlibSequencer::finished() const noexcept {
    for (std::size_t i = 0; i < tracks_.size(); ++i) {
        if (tracks_[i].present && ((tracks_[i].flags & 0x40U) == 0 || shadow_[i].stopped == 0)) {
            return false;
        }
    }
    return true;
}

void AdlibSequencer::program_frequency(int channel, std::uint8_t note, std::uint16_t flags, int fine,
                                       const AdlibWrite& w) {
    // driver routine 0x843
    const auto ch = static_cast<std::uint8_t>(channel);
    if ((fine & 0x8000) == 0) {
        w(static_cast<std::uint8_t>(0xB0 + ch), 0);  // key off first (a pure pitch change keeps the key)
    }
    int index = note & 0x0F;
    int k = static_cast<std::int8_t>(fine & 0xFF);
    if ((fine & 0x80) != 0 && index == 0) {
        // a negative fine pitch below note 0 reads the previous octave's top note
        if ((note & 0x70) != 0) {
            note = static_cast<std::uint8_t>(note - 0x10);
        }
        index = 12;
    }
    if ((note & 0x80) != 0) {
        flags = 0x40;
    }
    const int fnum = fnum_for(std::min(index, 12), k);
    w(static_cast<std::uint8_t>(0xA0 + ch), static_cast<std::uint8_t>(fnum & 0xFF));
    int high = ((note & 0x70) >> 2) + (fnum >> 8);
    if ((flags & 0x40U) == 0) {
        high |= 0x20;
    }
    w(static_cast<std::uint8_t>(0xB0 + ch), static_cast<std::uint8_t>(high));
}

void AdlibSequencer::note_event(int channel, std::uint8_t note, std::uint16_t flags, int fine, const AdlibWrite& w) {
    // driver routine 0x7B4 with the melodic flag cleared (the driver's reset clears it, so the voices 6..10 always
    // take the rhythm routing, also in "melodic only" files)
    if (channel < 6) {
        program_frequency(channel, note, flags, fine, w);
        return;
    }
    if (channel == 6) {
        program_frequency(channel, note, 0x40, fine, w);
    } else if (channel == 8 && (note & 0x80) == 0) {
        program_frequency(8, note, 0x40, fine, w);
        int octave = note & 0x70;
        int n = (note & 0x0F) + 7;  // the snare/hi-hat voice 7 sounds a fifth above
        if (n >= 12) {
            n -= 12;
            if (octave != 0x70) {
                octave += 0x10;
            }
        }
        program_frequency(7, static_cast<std::uint8_t>(octave | n), 0x40, fine, w);
    }
    const std::uint8_t mask = kRhythmBits[static_cast<std::size_t>(channel - 6)];
    std::uint8_t value = static_cast<std::uint8_t>(~mask & bd_);
    w(0xBD, value);
    if ((flags & 0x40U) == 0 && (note & 0x80) == 0) {
        value = static_cast<std::uint8_t>(value | mask);
        w(0xBD, value);
    }
    bd_ = value;
}

namespace {

// Driver routine 0x8B4: one operator's registers; `base` is the instrument byte offset of the operator's group (0 or
// 6).
void write_operator(const std::array<std::uint8_t, 13>& ins, std::size_t base, std::uint8_t op, const AdlibWrite& w) {
    const std::uint8_t c0 = feedback_channel(op);
    if (c0 != 0xFF) {
        w(static_cast<std::uint8_t>(0xC0 + c0), ins[base + 3]);
    }
    w(static_cast<std::uint8_t>(0x60 + op), ins[base + 5]);
    w(static_cast<std::uint8_t>(0x80 + op), ins[base + 6]);
    w(static_cast<std::uint8_t>(0x20 + op), ins[base + 2]);
    w(static_cast<std::uint8_t>(0xE0 + op), ins[base + 4]);
}

// Driver routine 0x774: total level of an operator from the instrument's level byte and a 0..127 volume.
void write_level(const std::array<std::uint8_t, 13>& ins, std::size_t base, std::uint8_t op, int volume,
                 const AdlibWrite& w) {
    if (op == 0xFF) {
        return;
    }
    const int level = ins[base + 1] & 0x3F;
    const int scaled = (2 * level * volume + 0x7F) / 0xFE;
    w(static_cast<std::uint8_t>(0x40 + op),
      static_cast<std::uint8_t>((ins[base + 1] & 0xC0) | ((0x3F - scaled) & 0x3F)));
}

}  // namespace

void AdlibSequencer::program_instrument(int channel, int instrument, const AdlibWrite& w) {
    static const std::array<std::uint8_t, 13> kEmpty{};
    const auto& ins = static_cast<std::size_t>(instrument) < song_.instruments.size()
                          ? song_.instruments[static_cast<std::size_t>(instrument)].bytes
                          : kEmpty;
    const std::uint16_t ops = (melodic_table_ ? kMelodicOps : kRhythmOps)[static_cast<std::size_t>(channel)];
    write_operator(ins, 0, static_cast<std::uint8_t>(ops & 0xFF), w);
    if ((ops >> 8U) != 0xFF) {
        write_operator(ins, 6, static_cast<std::uint8_t>(ops >> 8U), w);
    }
}

void AdlibSequencer::program_levels(int channel, int instrument, int mod_volume, int car_volume, const AdlibWrite& w) {
    static const std::array<std::uint8_t, 13> kEmpty{};
    const auto& ins = static_cast<std::size_t>(instrument) < song_.instruments.size()
                          ? song_.instruments[static_cast<std::size_t>(instrument)].bytes
                          : kEmpty;
    const std::uint16_t ops = (melodic_table_ ? kMelodicOps : kRhythmOps)[static_cast<std::size_t>(channel)];
    write_level(ins, 0, static_cast<std::uint8_t>(ops & 0xFF), mod_volume, w);
    write_level(ins, 6, static_cast<std::uint8_t>(ops >> 8U), car_volume, w);
}

void AdlibSequencer::reset_hardware(const AdlibWrite& w) {
    // driver routine 0x8FE (also clears the driver's melodic flag, see note_event)
    w(0xBD, bd_);
    w(0x60, 0x04);  // attack/decay and sustain/release of operator 0: quiet defaults
    w(0x80, 0x04);
    w(0x08, 0x00);
    w(0x01, 0x20);
    for (std::uint8_t c = 0; c < 9; ++c) {
        w(static_cast<std::uint8_t>(0xA0 + c), 0);
        w(static_cast<std::uint8_t>(0xB0 + c), 0);
    }
    shadow_.fill(Shadow{});
    for (std::uint8_t c = 6; c < 9; ++c) {
        w(static_cast<std::uint8_t>(0xA0 + c), 0);
        w(static_cast<std::uint8_t>(0xB0 + c), 0);
    }
    program_frequency(8, 0, 0x40, 0, w);
    program_frequency(7, 7, 0x40, 0, w);
}

void AdlibSequencer::begin(const AdlibWrite& write) {
    // INT F0 AH=2 at game start: the chip is reset with the driver's default rhythm bit.
    bd_ = 0x20;
    melodic_table_ = false;
    reset_hardware(write);
    // AH=6: load the song; AH=4: reset; AH=0x0A twice: volume 127 and start (0xA0 = start + loop, 0x80 = start).
    melodic_table_ = song_.melodic_only;
    bd_ = static_cast<std::uint8_t>(song_.bd_flags | (song_.melodic_only ? 0 : 0x20));
    for (std::size_t i = 0; i < tracks_.size(); ++i) {
        tracks_[i] = Track{};
        tracks_[i].present = song_.track_offset[i] != 0;
        tracks_[i].start = song_.track_offset[i];
    }
    reset_hardware(write);
    for (std::size_t i = 0; i < tracks_.size(); ++i) {
        Track& t = tracks_[i];
        if (!t.present) {
            continue;
        }
        t.volume = 0x7F;
        t.attenuation = 0;
        shadow_[i] = Shadow{};
        t.flags = static_cast<std::uint16_t>(0x02 | (loop_ ? 0x20 : 0));
    }
}

void AdlibSequencer::run_events(Track& t) {
    // Reads events until one with bit 7 set (driver routine 0x979, loop at 0x9C2).
    const auto& d = song_.data;
    for (int guard = 0; guard < 100000; ++guard) {
        if (t.pos >= d.size()) {
            // ran off the file (a damaged song): treat it as the end of the track
            t.flags = static_cast<std::uint16_t>(t.flags | 0x02U | ((t.flags & 0x20U) == 0 ? 0x40U : 0U));
            return;
        }
        const std::uint8_t cmd = d[t.pos];
        const std::uint8_t param = t.pos + 1 < d.size() ? d[t.pos + 1] : 0;
        t.pos += 2;
        const std::uint8_t op = cmd & 0x7FU;
        switch (op) {
            case adlib_op::end:
                t.flags = static_cast<std::uint16_t>(t.flags | 0x02U);
                if ((t.flags & 0x20U) == 0) {
                    t.flags = static_cast<std::uint16_t>(t.flags | 0x40U);
                }
                return;  // the files end a track with a single 0x80 byte
            case adlib_op::wait: {
                const std::uint8_t extra = t.pos < d.size() ? d[t.pos] : 0;
                ++t.pos;
                t.counter = t.reload = static_cast<std::uint16_t>(param | (extra << 8U));
                break;
            }
            case adlib_op::note:
                t.note = param;
                break;
            case adlib_op::instrument:
                t.instrument = param;
                break;
            case adlib_op::attenuation:
                t.attenuation = param;
                break;
            case adlib_op::fine_pitch:
                t.fine = param;
                break;
            default:  // 6 is a host callback the music files never use; 7..9 do nothing
                break;
        }
        if ((cmd & 0x80U) != 0) {
            return;
        }
    }
}

void AdlibSequencer::update_voice(int index, const AdlibWrite& w) {
    // driver routine 0x0AAD
    Track& t = tracks_[static_cast<std::size_t>(index)];
    Shadow& s = shadow_[static_cast<std::size_t>(index)];
    const std::uint16_t stopped = t.flags & 0x40U;
    if (stopped != s.stopped) {
        s.stopped = stopped;
        if (stopped != 0) {
            note_event(index, static_cast<std::uint8_t>((t.note & 0xFF) | 0x80), 0x40, t.fine, w);
            s = Shadow{};
            return;
        }
    }
    if (stopped != 0) {
        return;
    }
    if (s.link != 0 && (s.link & 1U) != 0) {  // first pass after a reset: forget what was programmed
        s.link = 0;
        s.level = 0xFF;
        s.instrument = 0xFF;
        s.note = 0xFFFF;
        s.fine = 0x9C;
    }
    const std::uint16_t ops = (melodic_table_ ? kMelodicOps : kRhythmOps)[static_cast<std::size_t>(index)];
    if (ops == 0xFFFF) {
        return;  // the voice does not exist in this song's layout
    }
    if (t.instrument != s.instrument) {
        s.instrument = t.instrument;
        program_instrument(index, t.instrument, w);
        s.level = 0xFF;
    }
    int level = static_cast<int>(t.volume) - t.attenuation;
    level = level < 0 ? 0 : level;
    if (static_cast<std::uint8_t>(level) != s.level) {
        s.level = static_cast<std::uint8_t>(level);
        const bool single = (ops >> 8U) == 0xFF;
        program_levels(index, t.instrument, single ? level : t.volume, level, w);
    }
    // pitch
    const std::uint16_t note = t.note;
    int fine = t.fine;
    if (t.fine != s.fine) {
        s.fine = t.fine;
        if (note == s.note) {
            fine |= 0x8000;  // same note, only the pitch moved: no new key press
        }
    } else if (note == s.note) {
        return;
    }
    const std::uint16_t marked = static_cast<std::uint16_t>(note | 0x8000U);
    s.note = marked;
    t.note = marked;
    note_event(index, static_cast<std::uint8_t>(note & 0xFF), t.flags, fine, w);
}

void AdlibSequencer::tick(const AdlibWrite& write) {
    for (int i = 0; i < kAdlibTracks; ++i) {
        Track& t = tracks_[static_cast<std::size_t>(i)];
        if ((t.flags & 0x40U) == 0) {
            if ((t.flags & 0x02U) != 0) {  // restart pending: read the first events right away
                t.pos = t.start;
                t.flags = static_cast<std::uint16_t>(t.flags & ~0x02U);
                run_events(t);
            } else if (--t.counter == 0) {
                t.counter = t.reload;
                run_events(t);
            }
        }
        update_voice(i, write);
    }
}

// --- player -------------------------------------------------------------------------------------------------------

AdlibPlayer::AdlibPlayer(AdlibSong song, bool loop) : song_(std::move(song)), sequencer_(song_, loop) {
    sequencer_.begin([this](std::uint8_t reg, std::uint8_t value) { opl_.write(reg, value); });
}

void AdlibPlayer::render(std::span<std::int16_t> out) {
    const std::size_t frames = out.size() / 2;
    std::size_t done = 0;
    mono_.resize(512);
    while (done < frames) {
        if (samples_left_ == 0) {
            if (!sequencer_.finished()) {
                sequencer_.tick([this](std::uint8_t reg, std::uint8_t value) { opl_.write(reg, value); });
                ++ticks_;
            }
            tick_phase_ += Opl2::kSampleRate;  // rate / 60 is not an integer: carry the remainder
            samples_left_ = tick_phase_ / kAdlibTickHz;
            tick_phase_ %= kAdlibTickHz;
        }
        const std::size_t n = std::min<std::size_t>({frames - done, samples_left_, mono_.size()});
        opl_.generate(std::span<std::int16_t>(mono_.data(), n));
        for (std::size_t i = 0; i < n; ++i) {
            out[(done + i) * 2] = mono_[i];
            out[(done + i) * 2 + 1] = mono_[i];
        }
        done += n;
        samples_left_ -= static_cast<std::uint32_t>(n);
        if (sequencer_.finished()) {
            tail_samples_ += static_cast<std::uint32_t>(n);
            if (tail_samples_ >= 2 * Opl2::kSampleRate) {  // release tails are over after about 2 s
                finished_ = true;
            }
        }
    }
}

}  // namespace oa4::formats
