#pragma once
// What the player sees of a news event (docs/spec/city-and-market.md 6.8, ui.md 3.1): the picture show of news_event
// step 4 (NEWS<n>.256 with NEWS<n>.PAL and the clip NEWS.VOC) and the secretary's message of step 5 (speaker 0x23,
// a DIAL record per event). The texts and pictures are the player's own files; only record numbers live here.
#include <cstdint>
#include <string>
#include <string_view>

namespace oa4::app {

inline constexpr int kSecretary = 0x23;  // PNAME record of the private secretary (portrait 30)

// The DIAL record news_event shows for event n (1..149) after its picture show, 0 = no message. 0xA0 is passed on
// as the original does: show_message drops that record number, so those events show the picture only.
[[nodiscard]] unsigned news_dialog(unsigned n) noexcept;
// "NEWS0056.256" for n = 0x38 (decimal, four digits) and its palette file.
[[nodiscard]] std::string news_picture(unsigned n);
[[nodiscard]] std::string news_palette(unsigned n);
// The animated variant (2767:08ae with video on, ui.md 3.2): "RE_057.256" / "RE_057.FLC" for n = 0x39 (decimal, three
// digits), shown over PLTJ.COL bank 3. News 3 never animates (its RE_003 files exist but are not used).
[[nodiscard]] std::string news_animation_picture(unsigned n);
[[nodiscard]] std::string news_animation(unsigned n);
inline constexpr unsigned kNewsNeverAnimated = 3;
inline constexpr const char* kNewsAnimationPalette = "PLTJ.COL";
inline constexpr int kNewsAnimationBank = 3;

// The first new game after the program start (DS:0x255A = 1, economy.md 12 step 2): the plain title picture, the
// secretary's own text (EXE string DS:0x52D3, speaker 0x87 = secretary variant 1, dialog 1 + 10) over it, then news
// 0x38 (the "today's paper" newspaper).
inline constexpr const char* kIntroPicture = "OVER05.256";
inline constexpr std::uint32_t kIntroText = 0x52D3;
inline constexpr int kIntroSpeaker = 1000 + 0x87;
inline constexpr int kIntroDialog = 1 + 10;
inline constexpr unsigned kIntroNews = 0x38;

// The Christmas and New Year greetings (ui.md 3.3, sim_hourly 1177:19b1): at 8:00 on 25 December after news 0x37 and
// on 1 January after news 0x73, 403b:04d6(0x87, 2 / 3, text) = the secretary variant 1 with the own text DS:0x3222 /
// DS:0x3259, dialog 2 / 3 + 10 (voice 1301002.CD / 1301003.CD).
inline constexpr std::uint32_t kChristmasText = 0x3222;
inline constexpr std::uint32_t kNewYearText = 0x3259;
inline constexpr int kGreetingSpeaker = 1000 + 0x87;

// The takeover warning of the weekly stock job (city-and-market.md 4.5): own text DS:0x5884, speaker 0x23 + 1000,
// dialog 4 + 10.
// Milestones (economy.md 11, 58e8:0008): the EXE format with one %ld (billions of DM, or the track-length threshold)
// as an own text, show_message(0x46F, 1) = secretary variant 1.
inline constexpr std::uint32_t kMilestoneCashText = 0x5B86;
inline constexpr std::uint32_t kMilestoneTrackText = 0x5BBC;
inline constexpr int kMilestoneSpeaker = 0x46F;
inline constexpr int kMilestoneDialog = 1;

inline constexpr std::uint32_t kTakeoverWarningText = 0x5884;
inline constexpr int kTakeoverSpeaker = 1000 + kSecretary;
inline constexpr int kTakeoverDialog = 4 + 10;

// The other own texts the original copies into its message buffer 6a1a:5D5A (ui.md 3, issue #160): the broker's
// takeover offer of the Börse (518d:01c0, %s = company name), the volume refusal of a buy (518d:0f24, %ld = volume x
// 10), the bank closed by a news event (58ff:0002) and the sixth loan (58ff:0788).
inline constexpr std::uint32_t kStockOfferText = 0x58BB;
inline constexpr std::uint32_t kStockVolumeText = 0x5922;
inline constexpr std::uint32_t kBankClosedText = 0x5C26;
inline constexpr std::uint32_t kLoanSlotsText = 0x5C69;

// An EXE format with its first `%s` or `%ld` replaced by `arg` (the original's sprintf with one argument); a format
// without one comes back unchanged.
[[nodiscard]] std::string fill_exe_format(std::string_view format, std::string_view arg);

}  // namespace oa4::app
