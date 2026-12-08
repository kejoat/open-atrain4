#pragma once
// AdLib music of the English floppy edition: the NW<n>.ADD files ("ADLM") and a port of the sequencer of the
// resident driver ADLIBM.COM (docs/spec/formats/adlib-music.md). The parser validates and exposes the file; the
// sequencer turns it into the OPL2 register writes the driver makes at 60 Hz; AdlibPlayer renders it with Opl2.
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <vector>

#include "oa4/formats/opl2.hpp"

namespace oa4::formats {

inline constexpr int kAdlibTracks = 11;  // OPL2 rhythm layout: 6 melodic voices, bass drum, snare, tom, cymbal, hi-hat
inline constexpr std::uint32_t kAdlibTickHz = 60;  // the game calls the driver's tick from its 60 Hz timer interrupt

// Operation codes of a track event (low 7 bits of the first byte; bit 7 ends the tick's processing).
namespace adlib_op {
inline constexpr std::uint8_t end = 0;          // end of track (a single byte, no parameter)
inline constexpr std::uint8_t wait = 1;         // parameter + 1 extra byte: 16-bit tick count
inline constexpr std::uint8_t note = 2;         // octave/note byte, bit 7 = key off
inline constexpr std::uint8_t instrument = 3;   // instrument number
inline constexpr std::uint8_t attenuation = 4;  // volume attenuation of the track (0 = full)
inline constexpr std::uint8_t fine_pitch = 5;   // signed index into the fine-tune table, 0 = exact
inline constexpr std::uint8_t callback = 6;     // far call into the host program (never used by the music files)
}  // namespace adlib_op

struct AdlibEvent {
    std::uint8_t op = 0;     // adlib_op::*
    bool yield = false;      // bit 7 of the op byte
    std::uint8_t param = 0;  // second byte
    std::uint16_t wait = 0;  // wait: tick count (param | extra << 8)
};

struct AdlibInstrument {
    // [0] unused tag byte, [1] modulator key-scale/level, [2] modulator 0x20, [3] feedback/connection (0xC0),
    // [4] modulator waveform, [5] modulator 0x60, [6] modulator 0x80, [7] carrier key-scale/level, [8] carrier 0x20,
    // [9] unused, [10] carrier waveform, [11] carrier 0x60, [12] carrier 0x80.
    std::array<std::uint8_t, 13> bytes{};
};

struct AdlibSong {
    std::string name;
    std::vector<std::uint8_t> data;  // the whole file
    std::uint8_t bd_flags = 0;       // byte 0x3C: initial rhythm register bits (tremolo/vibrato depth)
    bool melodic_only = false;       // byte 0x3D != 0: voices 9 and 10 do not exist, no hardware rhythm mode
    std::vector<AdlibInstrument> instruments;
    std::array<std::uint32_t, kAdlibTracks> track_offset{};  // 0 = the voice has no track
    std::array<std::uint32_t, kAdlibTracks> track_end{};     // offset just after the end event

    [[nodiscard]] bool has_track(int track) const noexcept {
        return track >= 0 && track < kAdlibTracks && track_offset[static_cast<std::size_t>(track)] != 0;
    }
    // The events of one track including the end event; throws FormatError for a missing track.
    [[nodiscard]] std::vector<AdlibEvent> events(int track) const;
    // Sum of the wait events of a track (one pass), in ticks.
    [[nodiscard]] std::uint64_t track_ticks(int track) const;
    // Longest track in ticks (one pass).
    [[nodiscard]] std::uint64_t duration_ticks() const;
};

// Throws FormatError (what, where, which values) when the file is not a well-formed ADLM file.
[[nodiscard]] AdlibSong parse_adlib_music(std::span<const std::uint8_t> data, const std::string& name);

using AdlibWrite = std::function<void(std::uint8_t reg, std::uint8_t value)>;

// The driver's sequencer: begin() makes the writes of the driver reset and the start of the song (looping or
// not, like the game's music_play), tick() one 60 Hz interrupt.
class AdlibSequencer {
public:
    AdlibSequencer(const AdlibSong& song, bool loop);

    void begin(const AdlibWrite& write);
    void tick(const AdlibWrite& write);
    // Every track that exists has ended (only possible without looping).
    [[nodiscard]] bool finished() const noexcept;

private:
    struct Track {
        bool present = false;
        std::uint16_t flags = 0x40;  // 0x40 stopped, 0x20 loops, 0x02 restart pending
        std::size_t start = 0;
        std::size_t pos = 0;
        std::uint16_t counter = 0;
        std::uint16_t reload = 0;
        std::uint16_t note = 0;
        std::uint8_t fine = 0;
        std::uint8_t instrument = 0;
        std::uint8_t attenuation = 0;
        std::uint8_t volume = 0x7F;
    };
    struct Shadow {  // what the driver last programmed for a voice (so it only writes changes)
        std::uint16_t note = 0xFFFF;
        std::uint16_t stopped = 0x40;
        std::uint8_t instrument = 0xFF;
        std::uint8_t level = 0xFF;
        std::uint8_t fine = 0x9C;
        std::uint16_t link = 0xFFFF;
    };

    void reset_hardware(const AdlibWrite& w);
    void run_events(Track& t);
    void update_voice(int index, const AdlibWrite& w);
    void note_event(int channel, std::uint8_t note, std::uint16_t flags, int fine, const AdlibWrite& w);
    void program_frequency(int channel, std::uint8_t note, std::uint16_t flags, int fine, const AdlibWrite& w);
    void program_instrument(int channel, int instrument, const AdlibWrite& w);
    void program_levels(int channel, int instrument, int mod_volume, int car_volume, const AdlibWrite& w);

    const AdlibSong& song_;
    bool loop_;
    std::array<Track, kAdlibTracks> tracks_{};
    std::array<Shadow, kAdlibTracks> shadow_{};
    std::uint8_t bd_ = 0x20;
    bool melodic_table_ = false;
};

// Renders a song through the sequencer and Opl2 as stereo 16-bit PCM at Opl2::kSampleRate.
class AdlibPlayer {
public:
    AdlibPlayer(AdlibSong song, bool loop);
    AdlibPlayer(const AdlibPlayer&) = delete;
    AdlibPlayer& operator=(const AdlibPlayer&) = delete;
    AdlibPlayer(AdlibPlayer&&) = delete;
    AdlibPlayer& operator=(AdlibPlayer&&) = delete;
    ~AdlibPlayer() = default;

    // Fills `out` (interleaved left/right, a multiple of 2 samples).
    void render(std::span<std::int16_t> out);
    // The song ended and the last notes have faded out.
    [[nodiscard]] bool finished() const noexcept { return finished_; }
    [[nodiscard]] std::uint64_t ticks() const noexcept { return ticks_; }

private:
    AdlibSong song_;
    AdlibSequencer sequencer_;
    Opl2 opl_;
    std::uint32_t tick_phase_ = 0;    // samples carried over between ticks (rate / 60 is not an integer)
    std::uint32_t samples_left_ = 0;  // of the current tick
    std::uint64_t ticks_ = 0;
    std::uint32_t tail_samples_ = 0;  // silence rendered after the sequencer finished
    bool finished_ = false;
    std::vector<std::int16_t> mono_;
};

}  // namespace oa4::formats
