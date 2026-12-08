#include "oa4/app/news_notices.hpp"

#include <algorithm>
#include <array>
#include <format>

namespace oa4::app {
namespace {

// news_event 4d31:0852 step 5: the record each id passes to show_message(0x23, record) after the picture show
// (the jump table at 4d31:09d6; verified in the oracle for every id, city-and-market.md 6.8). Index n - 1.
constexpr std::array<std::uint8_t, 149> kDialog{
    0x95, 0x95, 0x8D, 0x8D, 0x97, 0x00, 0x9F, 0x00, 0xA1, 0x90,  // 1..10
    0x90, 0x91, 0x92, 0xA0, 0xA0, 0xA0, 0x9E, 0x9E, 0x9E, 0x00,  // 11..20
    0x00, 0x00, 0x00, 0x9D, 0xA0, 0x9D, 0x9E, 0x9E, 0xA0, 0xA8,  // 21..30
    0xA8, 0xA0, 0xA0, 0x9E, 0x93, 0x93, 0x93, 0xA2, 0x93, 0x9A,  // 31..40
    0x8F, 0x98, 0xA0, 0x00, 0x9D, 0x8E, 0x9E, 0x00, 0xA3, 0xA0,  // 41..50
    0x9C, 0x9D, 0x96, 0xA4, 0x00, 0x00, 0x93, 0x00, 0xA5, 0x00,  // 51..60
    0x93, 0x00, 0x00, 0x96, 0x00, 0x9A, 0x8D, 0x9B, 0x93, 0x8E,  // 61..70
    0x00, 0x9E, 0x00, 0x93, 0x00, 0x99, 0x97, 0x9D, 0x8F, 0x94,  // 71..80
    0x94, 0x9D, 0x93, 0x8E, 0x9D, 0x9D, 0x8D, 0x9F, 0x00, 0x9D,  // 81..90
    0x94, 0x94, 0x99, 0x9D, 0x99, 0x00, 0x97, 0x93, 0x00, 0x9D,  // 91..100
    0x93, 0x9D, 0x9D, 0x9D, 0xA6, 0xA7, 0x93, 0x9D, 0x00, 0x93,  // 101..110
    0x9D, 0x00, 0xA0, 0xA0, 0x00, 0xA0, 0x00, 0x9E, 0x8F, 0x8F,  // 111..120
    0x8E, 0x00, 0xA9, 0xA6, 0xA7, 0x93, 0x9E, 0x9E, 0x93, 0x9D,  // 121..130
    0x93, 0x93, 0xA1, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,  // 131..140
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,        // 141..149
};

}  // namespace

std::string news_title(unsigned n, bool german) {
    struct Title {
        const char* de;
        const char* en;
    };
    // By the event (effect in city-and-market.md 6.3, headline of its picture, 6.9); only ids that never fire
    // (0x4B, 0x6D, 0x70) and ids without a picture-only show keep the plain report.
    Title t{"ZEITUNGSMELDUNG", "NEWS REPORT"};
    switch (n) {
        case 0x17:
            t = {"UEBERNAHME DURCH EIN KONZERN", "TAKEOVER BY A CORPORATION"};
            break;
        case 0x20:
            t = {"BANK GESCHLOSSEN", "BANK CLOSED"};
            break;
        case 0x30:
            t = {"AKTIENKURSE STEIGEN", "SHARE PRICES RISE"};
            break;
        case 0x37:
            t = {"FROHE WEIHNACHTEN", "MERRY CHRISTMAS"};
            break;
        case 0x38:
            t = {"A-IV-KURS SPRINGT", "A IV SHARE PRICE SURGES"};
            break;
        case 0x3A:
            t = {"ZIEL ERREICHT", "GOAL REACHED"};
            break;
        case 0x3F:
            t = {"ALLE KURSE STEIGEN", "ALL SHARE PRICES RISE"};
            break;
        case 0x41:
            t = {"ZINSEN STEIGEN", "INTEREST RATES RISE"};
            break;
        case 0x49:
            t = {"KURSSPRUNG BEI DREI FIRMEN", "THREE SHARES JUMP"};
            break;
        case 0x63:
            t = {"UNERWARTETE EINNAHME", "UNEXPECTED INCOME"};
            break;
        case 0x73:
            t = {"PROSIT NEUJAHR", "HAPPY NEW YEAR"};
            break;
        case 0x7A:
            t = {"UNERWARTETE AUSGABE", "UNEXPECTED EXPENSE"};
            break;
        case 0x06:
            t = {"WINTEREINBRUCH", "WINTER ARRIVES"};
            break;
        case 0x08:
            t = {"MEHRHEIT ERWORBEN", "MAJORITY STAKE ACQUIRED"};
            break;
        case 0x0E:
            t = {"FINANZEN WERDEN GEPRUEFT", "FINANCES UNDER AUDIT"};
            break;
        case 0x0F:
            t = {"INSIDERVERDACHT", "INSIDER TRADING SUSPICION"};
            break;
        case 0x10:
            t = {"DIREKTOREN VOR GERICHT", "DIRECTORS ON TRIAL"};
            break;
        case 0x14:
            t = {"KORRUPTIONSERMITTLUNG", "CORRUPTION INVESTIGATION"};
            break;
        case 0x15:
            t = {"GEHEIME ABSPRACHE MIT RIVALEN", "SECRET DEAL WITH RIVALS"};
            break;
        case 0x16:
            t = {"KONKURSGERUECHTE", "BANKRUPTCY RUMOURS"};
            break;
        case 0x19:
            t = {"DIREKTOREN VERURTEILT", "DIRECTORS CONVICTED"};
            break;
        case 0x1D:
            t = {"BOERSENAUFSICHT ERMITTELT", "EXCHANGE WATCHDOG PROBE"};
            break;
        case 0x21:
            t = {"RUECKTRITT DER NUMMER 2", "NUMBER 2 RESIGNS"};
            break;
        case 0x2B:
            t = {"TODESFALL IM KONZERN", "DEATH OF A KEY MEMBER"};
            break;
        case 0x2C:
            t = {"OLYMPIA-AUFTRAG", "OLYMPICS CONTRACT"};
            break;
        case 0x32:
            t = {"UNERWARTETE SCHULDEN", "UNEXPECTED DEBT"};
            break;
        case 0x3C:
            t = {"STEUERTERMIN", "TAX DEADLINE"};
            break;
        case 0x3E:
            t = {"VERKEHRSCHAOS", "TRAFFIC CHAOS"};
            break;
        case 0x47:
            t = {"GOLF-MODEWELLE", "GOLF CRAZE"};
            break;
        case 0x59:
            t = {"OLYMPIA-ERFOLG", "OLYMPICS SUCCESS"};
            break;
        case 0x60:
            t = {"SKI-WM IN DER STADT", "SKI WORLD CHAMPIONSHIP IN TOWN"};
            break;
        case 0x71:
            t = {"RUECKTRITT DER NUMMER 3", "NUMBER 3 RESIGNS"};
            break;
        case 0x72:
            t = {"RUECKTRITT DER NUMMER 4", "NUMBER 4 RESIGNS"};
            break;
        case 0x74:
            t = {"SCHWERE VERLUSTE", "HEAVY LOSSES"};
            break;
        case 0x75:
            t = {"WIRTSCHAFT IN DER KRISE", "ECONOMY STILL IN CRISIS"};
            break;
        default:
            if (n >= 0x85 && n <= 0x95) {
                t = {"BRANCHENBOOM", "SECTOR BOOM"};
            }
            break;
    }
    return german ? t.de : t.en;
}

unsigned news_dialog(unsigned n) noexcept {
    return n >= 1 && n <= kDialog.size() ? kDialog[n - 1] : 0U;
}

std::string news_picture(unsigned n) {
    return std::format("NEWS{:04}.256", n);
}

std::string news_palette(unsigned n) {
    return std::format("NEWS{:04}.PAL", n);
}

std::string floppy_news_picture(unsigned n, unsigned k) {
    const unsigned photo = (n == 0x1A || n == 0x3A || n == 0x79) ? 8U : n;
    return std::format("JOURNAL{}+TITRE{}+PHOTO{}.256", k & 1U, n, photo);
}

std::optional<FloppyNewsParts> parse_floppy_news_picture(std::string_view name) {
    constexpr std::string_view kJournal = "JOURNAL";
    constexpr std::string_view kTitre = "+TITRE";
    constexpr std::string_view kPhoto = "+PHOTO";
    constexpr std::string_view kExt = ".256";
    if (!name.starts_with(kJournal) || !name.ends_with(kExt)) {
        return std::nullopt;
    }
    name.remove_prefix(kJournal.size());
    name.remove_suffix(kExt.size());
    const auto number = [&name](std::string_view prefix, unsigned& out) {
        if (!prefix.empty()) {
            if (!name.starts_with(prefix)) {
                return false;
            }
            name.remove_prefix(prefix.size());
        }
        std::size_t digits = 0;
        unsigned v = 0;
        while (digits < name.size() && digits < 4 && name[digits] >= '0' && name[digits] <= '9') {
            v = v * 10U + static_cast<unsigned>(name[digits] - '0');
            ++digits;
        }
        if (digits == 0) {
            return false;
        }
        name.remove_prefix(digits);
        out = v;
        return true;
    };
    FloppyNewsParts p;
    if (!number({}, p.journal) || !number(kTitre, p.titre) || !number(kPhoto, p.photo) || !name.empty()) {
        return std::nullopt;
    }
    return p;
}

std::string news_animation_picture(unsigned n) {
    return std::format("RE_{:03}.256", n);
}

std::string news_animation(unsigned n) {
    return std::format("RE_{:03}.FLC", n);
}

std::string fill_exe_format(std::string_view format, std::string_view arg) {
    const std::size_t s = format.find("%s");
    const std::size_t ld = format.find("%ld");
    const std::size_t at = std::min(s, ld);
    if (at == std::string_view::npos) {
        return std::string{format};
    }
    const std::size_t len = at == ld ? 3 : 2;
    return std::string{format.substr(0, at)} + std::string{arg} + std::string{format.substr(at + len)};
}

}  // namespace oa4::app
