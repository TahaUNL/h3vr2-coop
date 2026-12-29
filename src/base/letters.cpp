#include "base/letters.hpp"

#include <algorithm>
#include <iterator>
#include <optional>
#include <vector>

#include "base/mutation.hpp"

namespace coop::letters {

namespace {

struct Range {
    u16 first, last;
};
template <size_t N>
bool among(const Range (&ranges)[N], u32 c) {
    if (c > 0xFFFF) return false;
    const auto at = std::partition_point(std::begin(ranges), std::end(ranges), [&](const Range& r) { return r.last < c; });
    return at != std::end(ranges) && c >= at->first;
}
constexpr bool in(u32 c, u32 first, u32 last) { return c >= first && c <= last; }

/// The marks of Unicode 16 in the scripts that are in use today (general category M).
constexpr Range kMarks[] = {
    {0x300, 0x36F},   {0x483, 0x489},   {0x591, 0x5BD},   {0x5BF, 0x5BF},   {0x5C1, 0x5C2},   {0x5C4, 0x5C5},   {0x5C7, 0x5C7},   {0x610, 0x61A},   {0x64B, 0x65F},
    {0x670, 0x670},   {0x6D6, 0x6DC},   {0x6DF, 0x6E4},   {0x6E7, 0x6E8},   {0x6EA, 0x6ED},   {0x711, 0x711},   {0x730, 0x74A},   {0x7A6, 0x7B0},   {0x7EB, 0x7F3},
    {0x7FD, 0x7FD},   {0x816, 0x819},   {0x81B, 0x823},   {0x825, 0x827},   {0x829, 0x82D},   {0x859, 0x85B},   {0x897, 0x89F},   {0x8CA, 0x8E1},   {0x8E3, 0x903},
    {0x93A, 0x93C},   {0x93E, 0x94F},   {0x951, 0x957},   {0x962, 0x963},   {0x981, 0x983},   {0x9BC, 0x9BC},   {0x9BE, 0x9C4},   {0x9C7, 0x9C8},   {0x9CB, 0x9CD},
    {0x9D7, 0x9D7},   {0x9E2, 0x9E3},   {0x9FE, 0x9FE},   {0xA01, 0xA03},   {0xA3C, 0xA3C},   {0xA3E, 0xA42},   {0xA47, 0xA48},   {0xA4B, 0xA4D},   {0xA51, 0xA51},
    {0xA70, 0xA71},   {0xA75, 0xA75},   {0xA81, 0xA83},   {0xABC, 0xABC},   {0xABE, 0xAC5},   {0xAC7, 0xAC9},   {0xACB, 0xACD},   {0xAE2, 0xAE3},   {0xAFA, 0xAFF},
    {0xB01, 0xB03},   {0xB3C, 0xB3C},   {0xB3E, 0xB44},   {0xB47, 0xB48},   {0xB4B, 0xB4D},   {0xB55, 0xB57},   {0xB62, 0xB63},   {0xB82, 0xB82},   {0xBBE, 0xBC2},
    {0xBC6, 0xBC8},   {0xBCA, 0xBCD},   {0xBD7, 0xBD7},   {0xC00, 0xC04},   {0xC3C, 0xC3C},   {0xC3E, 0xC44},   {0xC46, 0xC48},   {0xC4A, 0xC4D},   {0xC55, 0xC56},
    {0xC62, 0xC63},   {0xC81, 0xC83},   {0xCBC, 0xCBC},   {0xCBE, 0xCC4},   {0xCC6, 0xCC8},   {0xCCA, 0xCCD},   {0xCD5, 0xCD6},   {0xCE2, 0xCE3},   {0xCF3, 0xCF3},
    {0xD00, 0xD03},   {0xD3B, 0xD3C},   {0xD3E, 0xD44},   {0xD46, 0xD48},   {0xD4A, 0xD4D},   {0xD57, 0xD57},   {0xD62, 0xD63},   {0xD81, 0xD83},   {0xDCA, 0xDCA},
    {0xDCF, 0xDD4},   {0xDD6, 0xDD6},   {0xDD8, 0xDDF},   {0xDF2, 0xDF3},   {0xE31, 0xE31},   {0xE34, 0xE3A},   {0xE47, 0xE4E},   {0xEB1, 0xEB1},   {0xEB4, 0xEBC},
    {0xEC8, 0xECE},   {0xF18, 0xF19},   {0xF35, 0xF35},   {0xF37, 0xF37},   {0xF39, 0xF39},   {0xF3E, 0xF3F},   {0xF71, 0xF84},   {0xF86, 0xF87},   {0xF8D, 0xF97},
    {0xF99, 0xFBC},   {0xFC6, 0xFC6},   {0x102B, 0x103E}, {0x1056, 0x1059}, {0x105E, 0x1060}, {0x1062, 0x1064}, {0x1067, 0x106D}, {0x1071, 0x1074}, {0x1082, 0x108D},
    {0x108F, 0x108F}, {0x109A, 0x109D}, {0x135D, 0x135F}, {0x1712, 0x1715}, {0x1732, 0x1734}, {0x1752, 0x1753}, {0x1772, 0x1773}, {0x17B4, 0x17D3}, {0x17DD, 0x17DD},
    {0x180B, 0x180D}, {0x180F, 0x180F}, {0x1885, 0x1886}, {0x18A9, 0x18A9}, {0x1920, 0x192B}, {0x1930, 0x193B}, {0x1A17, 0x1A1B}, {0x1A55, 0x1A5E}, {0x1A60, 0x1A7C},
    {0x1A7F, 0x1A7F}, {0x1AB0, 0x1ACE}, {0x1B00, 0x1B04}, {0x1B34, 0x1B44}, {0x1B6B, 0x1B73}, {0x1B80, 0x1B82}, {0x1BA1, 0x1BAD}, {0x1BE6, 0x1BF3}, {0x1C24, 0x1C37},
    {0x1CD0, 0x1CD2}, {0x1CD4, 0x1CE8}, {0x1CED, 0x1CED}, {0x1CF4, 0x1CF4}, {0x1CF7, 0x1CF9}, {0x1DC0, 0x1DFF}, {0x20D0, 0x20F0}, {0x2CEF, 0x2CF1}, {0x2D7F, 0x2D7F},
    {0x2DE0, 0x2DFF}, {0x302A, 0x302F}, {0x3099, 0x309A}, {0xA66F, 0xA672}, {0xA674, 0xA67D}, {0xA69E, 0xA69F}, {0xA6F0, 0xA6F1}, {0xA802, 0xA802}, {0xA806, 0xA806},
    {0xA80B, 0xA80B}, {0xA823, 0xA827}, {0xA82C, 0xA82C}, {0xA880, 0xA881}, {0xA8B4, 0xA8C5}, {0xA8E0, 0xA8F1}, {0xA8FF, 0xA8FF}, {0xA926, 0xA92D}, {0xA947, 0xA953},
    {0xA980, 0xA983}, {0xA9B3, 0xA9C0}, {0xA9E5, 0xA9E5}, {0xAA29, 0xAA36}, {0xAA43, 0xAA43}, {0xAA4C, 0xAA4D}, {0xAA7B, 0xAA7D}, {0xAAB0, 0xAAB0}, {0xAAB2, 0xAAB4},
    {0xAAB7, 0xAAB8}, {0xAABE, 0xAABF}, {0xAAC1, 0xAAC1}, {0xAAEB, 0xAAEF}, {0xAAF5, 0xAAF6}, {0xABE3, 0xABEA}, {0xABEC, 0xABED}, {0xFB1E, 0xFB1E}, {0xFE00, 0xFE0F},
    {0xFE20, 0xFE2F},
};

bool is_arabic(u32 c) { return (in(c, 0x600, 0x6FF) && c != 0x61C) || in(c, 0x700, 0x74F) || in(c, 0x750, 0x77F) || in(c, 0x7C0, 0x7FF) || in(c, 0x840, 0x8FF) || (in(c, 0x1800, 0x18AF) && c != kLastApart); }
bool half_a_flag(u32 c) { return in(c, 0x1F1E6, 0x1F1FF); }
/// The am of Thai and Lao: half of it stands above the letter before it.
bool is_am(u32 c) { return c == 0xE33 || c == 0xEB3; }

// ---- the parts of a Korean syllable, for names that come in pieces
constexpr u32 kSyllables = 0xAC00;
bool is_lead(u32 c) { return in(c, 0x1100, 0x1112); }
bool is_vowel(u32 c) { return in(c, 0x1161, 0x1175); }
bool is_tail(u32 c) { return in(c, 0x11A8, 0x11C2); }

}  // namespace

u32 take(std::string_view& text) {
    constexpr u32 kBroken = 0xFFFD;
    const u8 first = u8(text[0]);
    text.remove_prefix(1);
    if (first < 0x80) return first;
    int more = first >= 0xF0 ? 3 : first >= 0xE0 ? 2 : 1;
    if (first < 0xC2 || first > 0xF4) return kBroken;
    u32 c = first & (0x3F >> more);
    const u32 lowest = more == 3 ? 0x10000 : more == 2 ? 0x800 : 0x80;
    for (; more > 0; more--) {
        if (text.empty() || (u8(text[0]) & 0xC0) != 0x80) return kBroken;
        c = c << 6 | (u8(text[0]) & 0x3F);
        text.remove_prefix(1);
    }
    return c < lowest || c > 0x10FFFF || in(c, 0xD800, 0xDFFF) ? kBroken : c;
}

void put(std::string& out, u32 c) {
    if (c < 0x80) {
        out += char(c);
        return;
    }
    const int more = c < 0x800 ? 1 : c < 0x10000 ? 2 : 3;
    out += char((0xF0 << (3 - more) & 0xFF) | c >> (6 * more));
    for (int i = more - 1; i >= 0; i--) out += char(0x80 | (c >> (6 * i) & 0x3F));
}

bool binds(u32 c) {
    for (const u32 v : {0x94D, 0x9CD, 0xA4D, 0xACD, 0xB4D, 0xC4D, 0xCCD, 0xD4D, 0x1039, 0x17D2})
        if (c == v) return true;
    return false;
}
bool is_of_india(u32 c) { return in(c, 0x900, 0xDFF) || in(c, 0x1000, 0x109F) || in(c, 0x1780, 0x17FF); }

bool is_mark(u32 c) { return c >= 0x300 && (among(kMarks, c) || in(c, 0x1F3FB, 0x1F3FF) || in(c, 0xE0020, 0xE007F)); }

bool piles_up(u32 c) { return is_mark(c) && (c < 0xFE00 || in(c, 0xFE20, 0xFE2F)); }

bool is_picture(u32 c) {
    return in(c, 0x1F000, 0x1FAFF) || in(c, 0x2600, 0x27BF) || in(c, 0x2300, 0x23FF) || in(c, 0x2B00, 0x2BFF) || in(c, 0x2190, 0x21FF) || in(c, 0x25A0, 0x25FF) || c == 0xA9 ||
           c == 0xAE || c == 0x203C || c == 0x2049 || c == 0x2122 || c == 0x2139 || c == 0x3030 || c == 0x303D || c == 0x3297 || c == 0x3299;
}

bool is_of_china(u32 c) { return in(c, 0x2E80, 0x2FDF) || in(c, 0x3400, 0x9FFF) || in(c, 0xF900, 0xFAFF) || in(c, 0x20000, 0x3FFFF); }

bool goes_with_china(u32 c) {
    // As the fonts of the five countries in the file of a Quest 3 have it.
    const bool stops = in(c, 0x3001, 0x3002) || c == 0xFF01 || c == 0xFF0C || c == 0xFF0E || in(c, 0xFF1A, 0xFF1B) || c == 0xFF1F;
    return (stops || in(c, 0x3220, 0x32B0) || in(c, 0x337B, 0x337F)) && !is_picture(c) && !COOP_MUT("commas_are_of_whoever_came_first");
}

constexpr std::string_view kWords[] = {"", "japan", "korea", "china", "taiwan", "hongkong"};
std::string_view word_for(Shapes shapes) { return kWords[size_t(shapes)]; }
Shapes shapes_from(std::string_view word) {
    const auto at = std::find(std::begin(kWords), std::end(kWords), word);
    return at == std::end(kWords) ? Shapes::Unsaid : Shapes(at - std::begin(kWords));
}
Shapes shapes_from(u8 number) { return number < std::size(kWords) ? Shapes(number) : Shapes::Unsaid; }

bool is_wide(u32 c) {
    return in(c, 0x1100, 0x115F) || in(c, 0x2E80, 0xA4CF) || in(c, 0xA960, 0xA97F) || in(c, 0xAC00, 0xD7A3) || in(c, 0xF900, 0xFAFF) || in(c, 0xFE30, 0xFE6F) || in(c, 0xFF01, 0xFF60) ||
           in(c, 0xFFE0, 0xFFE6) || in(c, 0x16FE0, 0x1B2FF) || in(c, 0x20000, 0x3FFFF) || (c >= 0x2300 && is_picture(c));
}

namespace {

/// Whether a character belongs to the sign that ends with `last` so far. `half`: that is the first half of a flag and nothing more.
bool goes_with(u32 last, u32 c, bool half) {
    return (half && half_a_flag(c)) || is_mark(c) || is_am(c) || is_joiner(c) || (last == kTogether && (is_picture(c) || is_of_india(c))) || (binds(last) && is_of_india(c)) ||
           (is_lead(last) && is_vowel(c)) || (is_vowel(last) && is_tail(c));
}

}  // namespace

size_t first_sign(std::string_view text) {
    if (text.empty()) return 0;
    const size_t all = text.size();
    u32 last = take(text);
    if (COOP_MUT("every_character_is_a_sign")) return all - text.size();
    for (bool half = half_a_flag(last); !text.empty(); half = false) {
        std::string_view rest = text;
        const u32 c = take(rest);
        if (!goes_with(last, c, half)) break;
        last = c;
        text = rest;
    }
    return all - text.size();
}

size_t last_sign(std::string_view text) {
    size_t at = 0;
    for (size_t n = first_sign(text); at + n < text.size(); n = first_sign(text.substr(at))) at += n;
    return at;
}

std::string cut(std::string_view text, size_t letters) {
    size_t used = 0, at = 0;
    while (at < text.size()) {
        const size_t n = first_sign(text.substr(at));
        std::string_view sign = text.substr(at, n);
        used += is_wide(take(sign)) ? 2 : 1;
        if (used > letters) return std::string(text.substr(0, at)) + "…";
        at += n;
    }
    return std::string(text);
}

bool is_joiner(u32 c) { return c == kApart || c == kTogether || c == kLastApart; }

bool has_a_meaning(u32 before, u32 joiner, u32 after) {
    if (joiner == kLastApart) return in(before, 0x180B, 0x18AA) && in(after, 0x1820, 0x18AA) && !COOP_MUT("mongolian_is_written_in_one");
    if (joiner == kApart) return (is_arabic(before) && is_arabic(after)) || (is_of_india(before) && is_of_india(after));
    if (joiner == kTogether) return ((is_picture(before) || in(before, 0xFE0E, 0xFE0F) || in(before, 0x1F3FB, 0x1F3FF)) && is_picture(after)) || (is_arabic(before) && is_arabic(after)) || is_of_india(before);
    return joiner == 0xFE0F && (is_picture(before) || (after == 0x20E3 && (in(before, '0', '9') || before == '#' || before == '*')));
}

void drop_idle_joiners(std::string& text) {
    while (!text.empty()) {
        size_t at = 0;
        u32 before = 0, last = 0;
        for (std::string_view rest = text; !rest.empty();) at = text.size() - rest.size(), before = last, last = take(rest);
        if (!is_joiner(last) || has_a_meaning(before, last, 0)) return;
        text.resize(at);
    }
}

size_t which_part(std::string_view behind_the_flag) {
    std::string_view rest = behind_the_flag;
    for (int letters = 0; !rest.empty() && letters <= 6; letters++) {
        const u32 c = take(rest);
        if (c == 0xE007F && letters > 0) return behind_the_flag.size() - rest.size();
        if (!in(c, 0xE0030, 0xE0039) && !in(c, 0xE0061, 0xE007A)) break;
    }
    return 0;
}

// ---- capitals

u32 small(u32 c) {
    if (c < 0x80) return in(c, 'A', 'Z') ? c + 0x20 : c;
    if (c == 0x130 || c == 0x131) return 'i';
    if (COOP_MUT("only_the_west_has_capitals") && c >= 0x100) return c == 0x11E || c == 0x15E ? c + 1 : c;
    if (in(c, 0xC0, 0xDE)) return c == 0xD7 ? c : c + 0x20;
    // Pairs of neighbours: the capital has the even number here, the odd one there.
    if (in(c, 0x100, 0x137) || in(c, 0x14A, 0x177) || in(c, 0x182, 0x185) || in(c, 0x1A0, 0x1A5) || in(c, 0x1DE, 0x1EF) || in(c, 0x1F8, 0x21F) || in(c, 0x222, 0x233) || in(c, 0x246, 0x24F) ||
        in(c, 0x370, 0x373) || in(c, 0x3D8, 0x3EF) || in(c, 0x460, 0x481) || in(c, 0x48A, 0x4BF) || in(c, 0x4D0, 0x52F) || in(c, 0x1E00, 0x1E95) || in(c, 0x1EA0, 0x1EFF))
        return c | 1;
    if (in(c, 0x139, 0x148) || in(c, 0x179, 0x17E) || in(c, 0x1CD, 0x1DC) || in(c, 0x4C1, 0x4CE)) return c + (c & 1);
    switch (c) {
        case 0x178: return 0xFF;
        case 0x187: case 0x18B: case 0x191: case 0x198: case 0x1A7: case 0x1AC: case 0x1AF: case 0x1B3: case 0x1B5: case 0x1B8: case 0x1BC: case 0x1F4: return c + 1;
        case 0x181: return 0x253;
        case 0x186: return 0x254;
        case 0x18F: return 0x259;
        case 0x190: return 0x25B;
        case 0x1C4: case 0x1C5: return 0x1C6;
        case 0x1C7: case 0x1C8: return 0x1C9;
        case 0x1CA: case 0x1CB: return 0x1CC;
        case 0x1F1: case 0x1F2: return 0x1F3;
        case 0x1E9E: return 0xDF;
        case 0x4C0: return 0x4CF;
        // Greek: the accents, and the s at the end of a word.
        case 0x386: case 0x3AC: return 0x3B1;
        case 0x388: case 0x3AD: return 0x3B5;
        case 0x389: case 0x3AE: return 0x3B7;
        case 0x38A: case 0x3AF: return 0x3B9;
        case 0x38C: case 0x3CC: return 0x3BF;
        case 0x38E: case 0x3CD: return 0x3C5;
        case 0x38F: case 0x3CE: return 0x3C9;
        case 0x390: return 0x3CA;
        case 0x3B0: return 0x3CB;
        case 0x3C2: return 0x3C3;
        default: break;
    }
    if (in(c, 0x391, 0x3AB) && c != 0x3A2) return c + 0x20;
    if (in(c, 0x410, 0x42F)) return c + 0x20;
    if (in(c, 0x400, 0x40F)) return c + 0x50;
    if (in(c, 0x531, 0x556)) return c + 0x30;                      // Armenian
    if (in(c, 0x1C90, 0x1CBF)) return c - 0x1C90 + 0x10D0;         // Georgian
    if (in(c, 0xFF21, 0xFF3A)) return c + 0x20;                    // the wide ones of Japanese
    return c;
}

u32 capital(u32 c) { return in(c, 0x561, 0x586) ? c - 0x30 : c; }

// ---- right to left

bool is_from_the_right(u32 c) { return in(c, 0x590, 0x8FF) || in(c, 0xFB1D, 0xFDFF) || in(c, 0xFE70, 0xFEFC) || in(c, 0x10800, 0x10FFF) || in(c, 0x1E800, 0x1EFFF); }

namespace {

using Text = std::u32string;

/// Of the scripts that are written from the right, and still without a direction of their own: ornaments, and brackets that are not turned round.
bool is_ornament(u32 c) {
    return in(c, 0x606, 0x607) || in(c, 0x60E, 0x60F) || c == 0x6DE || c == 0x6E9 || in(c, 0x7F6, 0x7F9) || in(c, 0xFD3E, 0xFD4F) || c == 0xFDCF || in(c, 0xFDFD, 0xFDFF);
}
/// A sign for the number behind it, or the end of a verse. It counts as a number.
bool is_of_a_number(u32 c) { return in(c, 0x600, 0x605) || c == 0x6DD || in(c, 0x890, 0x891) || c == 0x8E2; }

/// Which script it is of those in which a word has to be laid out as a whole. 0: one letter behind the other is right, or it is of no script.
u32 shaped_script(u32 c) {
    constexpr struct {
        u32 first, last, of;
    } kParts[] = {
        // One script in several places, or two that share one.
        {0x530, 0x58F, 0x530}, {0xFB13, 0xFB17, 0x530}, {0x10A0, 0x10FF, 0x10A0}, {0x1C90, 0x1CBF, 0x10A0}, {0x2D00, 0x2D2F, 0x10A0}, {0x13A0, 0x13FF, 0x13A0}, {0xAB70, 0xABBF, 0x13A0},
        {0x590, 0x5FF, 0x590}, {0x600, 0x6FF, 0x600}, {0x700, 0x74F, 0x700}, {0x750, 0x77F, 0x600}, {0x860, 0x86F, 0x700}, {0x870, 0x8FF, 0x600}, {0xF00, 0xFFF, 0xF00}, {0x1000, 0x109F, 0x1000},
        {0x1800, 0x18AF, 0x1800}, {0x19E0, 0x19FF, 0x1780}, {0x1A20, 0x1AAF, 0x1A20}, {0x1C80, 0x1CCF, 0}, {0xA8E0, 0xA8FF, 0x900}, {0xA930, 0xA95F, 0xA930}, {0xA960, 0xA97F, 0}, {0xA9E0, 0xA9FF, 0x1000},
        {0xAA60, 0xAA7F, 0x1000}, {0xFB1D, 0xFB4F, 0x590}, {0xFB50, 0xFDFF, 0x600}, {0xFE70, 0xFEFC, 0x600},
    };
    for (const auto& p : kParts)
        if (in(c, p.first, p.last)) return p.of;
    if (in(c, 0x1200, 0x139F) || in(c, 0x1400, 0x167F) || in(c, 0x2D30, 0x2D7F)) return c & ~0x3FFu;  // nothing joins there, but some letters stand closer together
    const bool others = in(c, 0x780, 0xEFF) || in(c, 0x1700, 0x1CFF) || in(c, 0xA800, 0xAAFF) || in(c, 0xABC0, 0xABFF) || in(c, 0x10A00, 0x10AFF) || in(c, 0x10D00, 0x10D3F) || in(c, 0x11000, 0x11FFF) ||
                        in(c, 0x1E900, 0x1E95F);
    return others ? c & ~0x7Fu : 0;
}

/// The letters of a Korean syllable that somebody has written one by one.
void put_syllables_together(Text& t) {
    Text out;
    out.reserve(t.size());
    for (const u32 c : t) {
        const u32 last = out.empty() ? 0 : out.back();
        if (is_lead(last) && is_vowel(c)) out.back() = kSyllables + ((last - 0x1100) * 21 + (c - 0x1161)) * 28;
        else if (in(last, kSyllables, 0xD7A3) && (last - kSyllables) % 28 == 0 && is_tail(c)) out.back() = last + (c - 0x11A7);
        else out.push_back(c);
    }
    t = std::move(out);
}

constexpr std::u32string_view kBrackets = U"()[]{}〈〉《》「」『』【】〔〕（）［］｛｝｢｣";

u32 mirrored(u32 c) {
    // "<" begins a command of the game's texts. Whoever has taken it out of a name is not to get it back out of the other one.
    if (c == '>' && !COOP_MUT("a_mirror_gives_orders")) return 0x2039;
    constexpr std::u32string_view kOthers = U"<>«»‹›≤≥";
    for (const std::u32string_view pairs : {kBrackets, kOthers})
        if (const size_t at = pairs.find(char32_t(c)); at != pairs.npos) return u32(pairs[at ^ 1]);
    return c;
}

// The rules of Unicode for texts in two directions (UAX 9), as far as a line of the mod needs them: no orders inside a text but those of alone().

enum class Way : u8 { Left, Right, RightArabic, Number, ArabicNumber, Sign, Between, AroundNumbers, Mark, Neutral };

Way way_of(u32 c) {
    if (is_mark(c)) return Way::Mark;
    if (in(c, '0', '9') || in(c, 0x6F0, 0x6F9)) return Way::Number;
    if (in(c, 0x660, 0x669) || c == 0x66B || c == 0x66C || is_of_a_number(c)) return Way::ArabicNumber;
    if (c == '.' || c == ',' || c == ':' || c == '/' || c == 0xA0 || c == 0x60C) return Way::Between;
    if (c == '-' || c == '+' || c == 0x2212) return Way::Sign;
    if (c == '%' || c == '$' || c == '#' || in(c, 0xA2, 0xA5) || in(c, 0xB0, 0xB1) || in(c, 0x609, 0x60A) || c == 0x66A || in(c, 0x20A0, 0x20CF)) return Way::AroundNumbers;
    if (is_ornament(c) && !COOP_MUT("ornaments_are_letters")) return Way::Neutral;
    if (is_from_the_right(c)) {
        const bool arabic = in(c, 0x600, 0x7BF) || in(c, 0x860, 0x8FF) || in(c, 0xFB50, 0xFDFF) || in(c, 0xFE70, 0xFEFC) || in(c, 0x1EE00, 0x1EEFF);
        return arabic || COOP_MUT("hebrew_numbers_are_arabic") ? Way::RightArabic : Way::Right;
    }
    if (c < 0x80) return in(c, 'A', 'Z') || in(c, 'a', 'z') ? Way::Left : Way::Neutral;
    if (in(c, 0x80, 0xBF)) return c == 0xAA || c == 0xB5 || c == 0xBA ? Way::Left : Way::Neutral;
    if (c == 0xD7 || c == 0xF7 || in(c, 0x2000, 0x2BFF) || in(c, 0x3000, 0x3004) || in(c, 0x3008, 0x3020) || in(c, 0x1F000, 0x1FAFF) || kBrackets.find(char32_t(c)) != kBrackets.npos)
        return Way::Neutral;
    return Way::Left;
}

bool is_letter(u32 c) {
    const Way way = way_of(c);
    return way == Way::Left || way == Way::Right || way == Way::RightArabic;
}

/// Where the word ends that begins at `from` and has to be laid out as a whole: letters of one script with their marks and joiners, or a picture of several.
/// An ornament is a word by itself: only the shaper knows how wide such a one is.
/// `from`: there is none.
size_t end_of_word(std::u32string_view t, size_t from) {
    size_t i = from + 1;
    if (const u32 script = is_letter(t[from]) ? shaped_script(t[from]) : 0) {
        const auto goes_on = [&](u32 c) { return is_mark(c) || is_joiner(c) || (is_letter(c) && shaped_script(c) == script); };
        while (i < t.size() && goes_on(t[i])) i++;
        return i;
    }
    if (is_ornament(t[from]) || is_of_a_number(t[from])) {
        while (i < t.size() && is_mark(t[i])) i++;
        return i;
    }
    for (bool half = half_a_flag(t[from]); i < t.size() && goes_with(t[i - 1], t[i], half); half = false) i++;
    const bool several = i > from + 1 && (is_picture(t[from]) || half_a_flag(t[from]) || t.substr(from, i - from).find(char32_t(0x20E3)) != t.npos);  // that is the frame of a key
    return several ? i : from;
}

/// One text in its own direction, into `out` as it is seen. A piece that keeps to itself is one neutral sign to those around it.
void lay(const Text& t, size_t from, size_t to, const Shape& shape, Text& out) {
    struct Item {
        size_t begin, end;  // a sign with its marks, a word that has been shaped, or what stands between a beginning and kEnd
        bool piece;
        Way way;
        std::optional<Text> shaped = {};
        int level = 0;
    };
    std::vector<Item> items;
    for (size_t i = from; i < to;) {
        if (is_begin(t[i])) {
            size_t end = i + 1;
            for (int depth = 1; end < to; end++)
                if ((depth += is_begin(t[end]) ? 1 : t[end] == kEnd ? -1 : 0) == 0) break;
            items.push_back({i + 1, end, true, Way::Neutral});
            i = std::min(end + 1, to);
            continue;
        }
        if (t[i] == kEnd) {
            i++;
            continue;
        }
        const Way way = way_of(t[i]);
        const size_t begin = i++, end = end_of_word(std::u32string_view(t).substr(0, to), begin);
        if (Text shaped; end > begin && shape && shape(std::u32string_view(t).substr(begin, end - begin), shaped)) {
            items.push_back({begin, i = end, false, way, std::move(shaped)});
            continue;
        }
        if (end > begin && !is_letter(t[begin])) i = end;  // a picture of several is one all the same
        while (i < to && (way_of(t[i]) == Way::Mark || is_joiner(t[i]))) i++;
        items.push_back({begin, i, false, way == Way::Mark ? Way::Neutral : way});
    }
    const auto is_strong = [](Way w) { return w == Way::Left || w == Way::Right || w == Way::RightArabic; };
    const auto strong = std::find_if(items.begin(), items.end(), [&](const Item& i) { return is_strong(i.way); });
    const int base = strong != items.end() && strong->way != Way::Left && !COOP_MUT("everything_begins_on_the_left") ? 1 : 0;
    const Way outside = base ? Way::Right : Way::Left;

    // Numbers, and the signs between and around them. Behind an Arabic letter a number is an Arabic one, and signs do not stay with it.
    Way last = outside;
    for (Item& i : items) {
        if (is_strong(i.way)) last = i.way;
        else if (i.way == Way::Number && last == Way::RightArabic) i.way = Way::ArabicNumber;
    }
    for (size_t k = 1; k + 1 < items.size(); k++) {
        const Way before = items[k - 1].way;
        if (before != items[k + 1].way) continue;
        if ((items[k].way == Way::Between && (before == Way::Number || before == Way::ArabicNumber)) || (items[k].way == Way::Sign && before == Way::Number)) items[k].way = before;
    }
    for (size_t k = 0; k < items.size();) {
        if (items[k].way != Way::AroundNumbers) {
            k++;
            continue;
        }
        size_t end = k;
        while (end < items.size() && items[end].way == Way::AroundNumbers) end++;
        const bool number = (k > 0 && items[k - 1].way == Way::Number) || (end < items.size() && items[end].way == Way::Number);
        for (; k < end; k++) items[k].way = number ? Way::Number : Way::Neutral;
    }
    last = outside;
    for (Item& i : items) {
        if (i.way == Way::Between || i.way == Way::Sign) i.way = Way::Neutral;
        if (i.way == Way::RightArabic) i.way = Way::Right;
        if (is_strong(i.way)) last = i.way;
        else if (i.way == Way::Number && last == Way::Left) i.way = Way::Left;
    }
    const auto side = [](Way w) { return w == Way::Left ? Way::Left : Way::Right; };  // a number counts as from the right
    // Two brackets that belong together have one direction: that of the text when something between them has it, else that of what is in them and before them.
    struct Pair {
        size_t open, close;
    };
    std::vector<Pair> pairs;
    std::vector<size_t> open;
    for (size_t k = 0; k < items.size(); k++) {
        const size_t which = items[k].piece || items[k].way != Way::Neutral ? kBrackets.npos : kBrackets.find(char32_t(t[items[k].begin]));
        if (which == kBrackets.npos) continue;
        if (which % 2 == 0) {
            open.push_back(k);
            continue;
        }
        const auto partner = std::find_if(open.rbegin(), open.rend(), [&](size_t o) { return t[items[o].begin] == u32(kBrackets[which - 1]); });
        if (partner == open.rend()) continue;
        pairs.push_back({*partner, k});
        open.erase(partner.base() - 1, open.end());
    }
    std::sort(pairs.begin(), pairs.end(), [](const Pair& a, const Pair& b) { return a.open < b.open; });
    if (COOP_MUT("brackets_are_no_pairs")) pairs.clear();
    for (const Pair& p : pairs) {
        bool as_the_text = false, other = false;
        for (size_t k = p.open + 1; k < p.close; k++)
            if (items[k].way != Way::Neutral) (side(items[k].way) == outside ? as_the_text : other) = true;
        if (!as_the_text && !other) continue;
        Way before = outside;
        for (size_t k = p.open; k-- > 0;)
            if (items[k].way != Way::Neutral) {
                before = side(items[k].way);
                break;
            }
        items[p.open].way = items[p.close].way = as_the_text ? outside : before;  // what is before them has the direction of the text or the other one, which is that in them
    }
    // What else has no direction takes that of its neighbours when they agree, else that of the text.
    for (size_t k = 0; k < items.size();) {
        if (items[k].way != Way::Neutral) {
            k++;
            continue;
        }
        size_t end = k;
        while (end < items.size() && items[end].way == Way::Neutral) end++;
        const Way before = k ? side(items[k - 1].way) : outside, behind = end < items.size() ? side(items[end].way) : outside;
        for (; k < end; k++) items[k].way = before == behind ? before : outside;
    }
    int highest = 0;
    for (Item& i : items) {
        i.level = i.way == Way::Right ? 1 : i.way == Way::Left ? base * 2 : 2;
        highest = std::max(highest, i.level);
    }
    for (int level = highest; level > 0; level--)
        for (auto run = items.begin(); run != items.end();) {
            run = std::find_if(run, items.end(), [&](const Item& i) { return i.level >= level; });
            const auto end = std::find_if(run, items.end(), [&](const Item& i) { return i.level < level; });
            std::reverse(run, end);
            run = end;
        }
    for (const Item& i : items) {
        if (i.piece) {
            lay(t, i.begin, i.end, shape, out);
            continue;
        }
        if (i.shaped) {
            out += *i.shaped;
            continue;
        }
        const bool turned = i.level % 2 != 0;
        const u32 c = turned ? mirrored(t[i.begin]) : t[i.begin];
        // The game breaks a line at a blank, and the beginning of a name would come into the second one.
        const char32_t first = c == ' ' && (turned || base) ? 0xA0 : c;
        // Marks of these scripts have no width and are painted over what comes behind them, so here they come first. The parts of a picture stay in their order.
        const bool marks_first = turned && !is_picture(t[i.begin]) && !half_a_flag(t[i.begin]);
        if (!marks_first && !is_joiner(first)) out += first;
        std::copy_if(t.begin() + ptrdiff_t(i.begin) + 1, t.begin() + ptrdiff_t(i.end), std::back_inserter(out), [](u32 m) { return !is_joiner(m); });
        if (marks_first && !is_joiner(first)) out += first;
    }
}

Text characters_of(std::string_view text) {
    Text t;
    t.reserve(text.size());
    while (!text.empty()) t.push_back(take(text));
    return t;
}
std::string utf8(const Text& t) {
    std::string out;
    out.reserve(t.size() * 2);
    for (const u32 c : t) put(out, c);
    return out;
}

/// Nothing in it needs more than one letter behind the other.
bool is_plain(std::string_view text) {
    return std::all_of(text.begin(), text.end(), [](char c) { return u8(c) < 0xD4; });
}

std::vector<std::string>& names_of_late() {
    static std::vector<std::string> names;
    return names;
}

/// More than the panel shows at once: it says each of its names in every frame, and none of them is to push out the one of a sentence, or to be a new one each time.
constexpr size_t kOfLate = 24;

void remember(std::string_view name) {
    if (name.empty() || COOP_MUT("a_name_in_a_sentence_is_forgotten")) return;
    std::vector<std::string>& names = names_of_late();
    std::string cleaned;
    if (!is_plain(name)) name = cleaned = as_written(name);
    const auto at = std::find(names.begin(), names.end(), name);
    if (at != names.end()) std::rotate(names.begin(), at, at + 1);
    else names.emplace(names.begin(), name);
    if (names.size() > kOfLate) names.pop_back();
}

/// It is one name that keeps to itself already, from its beginning to its end.
bool is_alone(std::string_view text) {
    if (text.empty() || !is_begin(take(text))) return false;
    for (int open = 1; !text.empty();) {
        const u32 c = take(text);
        if ((open += is_begin(c) ? 1 : c == kEnd ? -1 : 0) == 0) return text.empty();
    }
    return false;
}

}  // namespace

const std::vector<std::string>& lately() { return names_of_late(); }

std::string called(std::string_view name, Shapes shapes) {
    remember(name);
    return alone(name, shapes);
}

std::string alone(std::string_view name, Shapes shapes) {
    if (is_plain(name) || is_alone(name) || COOP_MUT("names_mix_with_the_sentence")) return std::string(name);
    std::string_view rest = name;
    bool apart = false;
    while (!rest.empty() && !apart) {
        const u32 c = take(rest);
        apart = is_from_the_right(c) || (is_of_china(c) && !COOP_MUT("china_is_one_for_the_whole_line"));
    }
    if (!apart) return std::string(name);
    std::string out;
    put(out, begin_of(shapes));
    out += name;
    put(out, kEnd);
    return out;
}

std::string as_written(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    while (!text.empty()) {
        const std::string_view from = text;
        const u32 c = take(text);
        if (!is_begin(c) && c != kEnd) out += from.substr(0, from.size() - text.size());
    }
    return out;
}

Shapes still_said(std::string_view name, Shapes shapes) {
    while (!name.empty())
        if (is_of_china(take(name))) return shapes;
    return Shapes::Unsaid;
}

void each_part(std::string_view text, const std::function<void(std::u32string_view, bool)>& f) {
    Text t = characters_of(text);
    put_syllables_together(t);
    const std::u32string_view all = t;
    for (size_t i = 0; i < t.size();) {
        const size_t end = COOP_MUT("no_word_is_a_whole") ? i : end_of_word(all, i), n = std::max<size_t>(end - i, 1);
        f(all.substr(i, n), end > i);
        i += n;
    }
}

std::string as_seen(std::string_view text, const Shape& shape) {
    if (is_plain(text)) return std::string(text);
    Text all = characters_of(text), out;
    int open = 0;  // pieces that go on in the next line
    for (auto line = all.begin();;) {
        const auto end = std::find(line, all.end(), U'\n');
        Text t = Text(size_t(open), char32_t(kBegin)).append(line, end);
        for (auto c = line; c != end; ++c) open = std::max(0, open + (is_begin(*c) ? 1 : *c == kEnd ? -1 : 0));
        put_syllables_together(t);
        lay(t, 0, t.size(), shape, out);
        if (end == all.end()) break;
        out += U'\n';
        line = end + 1;
    }
    return utf8(out);
}

}  // namespace coop::letters
