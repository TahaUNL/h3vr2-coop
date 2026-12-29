#include "game/letters/font_files.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <string_view>

#include "base/letters.hpp"
#include "base/log.hpp"
#include "base/mutation.hpp"
#include "game/letters/font_reader.hpp"

namespace coop::letters {

namespace fs = std::filesystem;

namespace {

constexpr u32 kPart = 0x80;

/// In which parts of Unicode the list has letters.
std::vector<u16> parts_of(FontReader& r, u64 list, u16 format) {
    std::vector<u16> parts;
    const auto add = [&](u32 first, u32 last) {
        for (u32 p = first / kPart; p <= std::min(last, 0x10FFFFu) / kPart; p++)
            if (parts.empty() || parts.back() < p) parts.push_back(u16(p));
    };
    if (format == 12) {
        const u32 groups = std::min(r.word(list + 12), 100'000u);
        r.ahead(list + 16, size_t(groups) * 12);
        for (u32 i = 0; i < groups && r; i++) add(r.word(list + 16 + u64(i) * 12), r.word(list + 16 + u64(i) * 12 + 4));
    } else {
        const u32 twice = r.half(list + 6);
        r.ahead(list + 14, size_t(twice) * 2 + 2);
        for (u32 i = 0; i < twice && r; i += 2)
            if (const u32 first = r.half(list + 16 + twice + i); first != 0xFFFF) add(first, r.half(list + 14 + i));
    }
    return parts;
}

/// The number of a letter's picture in a list of format 12: groups of letters that follow each other. 0: it is not there.
u32 find_in_groups(FontReader& r, u64 list, u32 letter) {
    u32 low = 0, high = r.word(list + 12);
    while (low < high) {
        const u32 middle = (low + high) / 2;
        const u64 group = list + 16 + u64(middle) * 12;
        if (letter > r.word(group + 4)) low = middle + 1;
        else if (letter < r.word(group)) high = middle;
        else return r.word(group + 8) + (letter - r.word(group));
    }
    return 0;
}

/// The same in format 4, which knows only the first 65536.
u32 find_in_segments(FontReader& r, u64 list, u32 letter) {
    if (letter > 0xFFFF) return 0;
    const u32 twice = r.half(list + 6);
    const u64 ends = list + 14, begins = ends + twice + 2, steps = begins + twice, places = steps + twice;
    u32 low = 0, high = twice / 2;
    while (low < high) {
        const u32 middle = (low + high) / 2;
        if (letter > r.half(ends + u64(middle) * 2)) low = middle + 1;
        else high = middle;
    }
    if (low >= twice / 2) return 0;
    const u32 begin = r.half(begins + u64(low) * 2);
    if (letter < begin) return 0;
    const u16 step = r.half(steps + u64(low) * 2), place = r.half(places + u64(low) * 2);
    if (!place) return u16(letter + step);
    const u16 picture = r.half(places + u64(low) * 2 + place + u64(letter - begin) * 2);
    return picture ? u16(picture + step) : 0;
}

/// Which files are for which letters, by the names that Android gives them. Only the order in which they are asked depends on it.
struct Hint {
    u32 first, last;
    std::string_view name;
};
constexpr Hint kHints[] = {
    {0x530, 0x58F, "Armenian"},   {0x590, 0x5FF, "Hebrew"},    {0x600, 0x6FF, "NaskhArabic"}, {0x700, 0x74F, "Syriac"},   {0x780, 0x7BF, "Thaana"},    {0x7C0, 0x7FF, "NKo"},
    {0x900, 0x97F, "Devanagari"}, {0x980, 0x9FF, "Bengali"},   {0xA00, 0xA7F, "Gurmukhi"},    {0xA80, 0xAFF, "Gujarati"}, {0xB00, 0xB7F, "Oriya"},     {0xB80, 0xBFF, "Tamil"},
    {0xC00, 0xC7F, "Telugu"},     {0xC80, 0xCFF, "Kannada"},   {0xD00, 0xD7F, "Malayalam"},   {0xD80, 0xDFF, "Sinhala"},  {0xE00, 0xE7F, "Thai"},      {0xE80, 0xEFF, "Lao"},
    {0xF00, 0xFFF, "Tibetan"},    {0x1000, 0x109F, "Myanmar"}, {0x10A0, 0x10FF, "Georgian"},  {0x1200, 0x139F, "Ethiopic"}, {0x13A0, 0x13FF, "Cherokee"}, {0x1400, 0x167F, "CanadianAboriginal"},
    {0x1780, 0x17FF, "Khmer"},    {0x1800, 0x18AF, "Mongolian"}, {0x1C90, 0x1CBF, "Georgian"}, {0x2D30, 0x2D7F, "Tifinagh"}, {0xA000, 0xA4CF, "SansYi"},   {0x1E900, 0x1E95F, "Adlam"},
};

constexpr std::string_view kOfAll = "CJK";  // Japan, Korea and China

std::string_view hint_for(u32 c) {
    if (is_picture(c) || (c >= 0x1F1E6 && c <= 0x1F1FF)) return "ColorEmoji";
    if (is_wide(c) || (c >= 0xFF61 && c <= 0xFFDC) || (c >= 0x1100 && c <= 0x11FF)) return kOfAll;
    for (const Hint& h : kHints)
        if (c >= h.first && c <= h.last) return h.name;
    return "";
}

/// Where every country has a file of its own for these signs, the one of each, in the order of which_of_china: so it is on a PC that runs the game (Venture lays the folder out of the fonts of
/// Windows, and gives the name of the headset's one file to the Chinese one), and so it was on older Androids. Few have one for Hong Kong; that of Taiwan is nearest.
constexpr std::string_view kOfCountry[] = {"SansJP", "SansKR", "SansSC", "SansTC", "SansHK"};
constexpr int kTaiwan = 3, kHongKong = 4;

/// Regular and without feet, like the letters of the game's menus; the ones of Android's own menus are lower, and marks have room there.
int rank_of(std::string_view name) {
    const auto has = [&](std::string_view part) { return name.find(part) != name.npos; };
    int rank = has("Regular") || has("VF") || has("Variable") ? 0 : 1;
    for (const std::string_view other : {"Serif", "Bold", "Italic", "Light", "Thin", "Medium", "Black", "Condensed", "Mono", "Clock", "Script", "Cutive", "ComingSoon"})
        if (has(other)) rank += 4;
    if (has("Serif") && has("NaskhArabic")) rank -= 4;
    return rank * 2 + (has("UI") ? 1 : 0);
}

}  // namespace

int which_of_china(std::string_view text, Shapes said) {
    if (said != Shapes::Unsaid && !COOP_MUT("nobody_hears_what_is_said")) return int(said) - 1;
    while (!text.empty()) {
        const u32 c = take(text);
        const auto in = [c](u32 first, u32 last) { return c >= first && c <= last; };
        const bool all = !COOP_MUT("only_the_usual_kana");  // the half-width ones too, those of the Ainu, letters of hangul that stand alone, and later ones
        if (in(0x3040, 0x30FF) || (all && (in(0x31F0, 0x31FF) || in(0xFF66, 0xFF9F)))) return 0;
        if (in(0xAC00, 0xD7A3) || in(0x1100, 0x11FF) || (all && (in(0x3131, 0x318E) || in(0xA960, 0xA97F) || in(0xD7B0, 0xD7FF) || in(0xFFA0, 0xFFDC)))) return 1;
        if (in(0x3100, 0x312F) || (all && in(0x31A0, 0x31BF))) return kTaiwan;
    }
    return 2;
}

void FontFiles::look() {
    looked_ = true;
    const auto begin = std::chrono::steady_clock::now();
    std::error_code none;
    for (fs::directory_iterator it(folder_, none), end; !none && it != end; it.increment(none)) {
        const std::string name = it->path().filename().string();
        if (!name.ends_with(".ttf") && !name.ends_with(".otf") && !name.ends_with(".ttc")) continue;
        Font f{.file = {folder_ + "/" + name}, .name = name, .rank = rank_of(name)};
        FontReader r(f.file.path);
        if (!r) continue;
        r.ahead(0, 1024);
        u64 at = 0;
        if (r.word(0) == tag("ttcf")) {  // several in one
            f.faces = int(r.word(8));
            at = r.word(12);
        }
        const int tables = r.half(at + 4);
        u32 letters_at = 0, sizes_at = 0;
        bool outlines = false, layers = false;
        for (int i = 0; i < std::min(tables, 64); i++) {
            const u64 entry = at + 12 + u64(i) * 16;
            const u32 table = r.word(entry);
            if (table == tag("cmap")) letters_at = r.word(entry + 8);
            if (table == tag("glyf") || table == tag("CFF ") || table == tag("CFF2")) outlines = true;
            if (table == tag("CBLC")) sizes_at = r.word(entry + 8);
            if (table == tag("COLR")) layers = true;
        }
        // Pictures that are made of coloured outlines the engine would draw without a colour, and most of them not at all.
        if (sizes_at) f.file.pictures = r.bytes<2>(sizes_at + 8 + 44)[1];  // Android's have one size
        if (!letters_at || !(f.file.pictures || (outlines && !layers))) continue;
        for (int i = 0, lists = r.half(letters_at + 2); i < std::min(lists, 32); i++) {
            const auto entry = r.bytes<8>(letters_at + 4 + u64(i) * 8);
            const u32 place = letters_at + (u32(entry[4]) << 24 | u32(entry[5]) << 16 | u32(entry[6]) << 8 | entry[7]);
            const bool of_unicode = entry[1] == 0 || (entry[1] == 3 && (entry[3] == 1 || entry[3] == 10));
            const u16 format = of_unicode ? r.half(place) : 0;
            if ((format == 4 && !f.format) || format == 12) f.format = format, f.list = place;
        }
        if (f.format) f.parts = parts_of(r, f.list, f.format);
        if (f.format && r) fonts_.push_back(std::move(f));
    }
    // Of those in colour the one with the finest pictures: a headset has one with half as many points besides Android's own.
    std::sort(fonts_.begin(), fonts_.end(), [](const Font& a, const Font& b) {
        if (a.file.pictures != b.file.pictures && !COOP_MUT("coarse_pictures_first")) return a.file.pictures > b.file.pictures;
        return a.rank != b.rank ? a.rank < b.rank : a.name < b.name;
    });
    COOP_INFO("letters: %zu fonts in %s, looked at in %.1f ms", fonts_.size(), folder_.c_str(), std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count());
}

std::optional<FontFile> FontFiles::with(std::u32string_view letters, int of_china) {
    if (!looked_) look();
    std::string_view hint;
    for (const u32 c : letters)
        if (hint.empty() && !COOP_MUT("no_hint_which_font")) hint = hint_for(c);
    const auto has_all = [&](const Font& f) {
        const auto may_have = [&](u32 c) { return std::binary_search(f.parts.begin(), f.parts.end(), u16(c / kPart)); };
        if (!std::all_of(letters.begin(), letters.end(), may_have) && !COOP_MUT("every_file_is_opened")) return false;
        opened_++;
        FontReader r(f.file.path);
        const auto has = [&](u32 c) { return (f.format == 12 ? find_in_groups(r, f.list, c) : find_in_segments(r, f.list, c)) != 0; };
        return r && std::all_of(letters.begin(), letters.end(), has) && r;
    };
    /// The first with this in its name, or without it.
    const auto first = [&](std::string_view part, bool with_it) {
        const auto at = std::find_if(fonts_.begin(), fonts_.end(), [&](const Font& f) { return (!part.empty() && f.name.find(part) != f.name.npos) == with_it && has_all(f); });
        return at == fonts_.end() ? nullptr : &*at;
    };
    const Font* font = first(hint, true);
    if (hint == kOfAll && font && font->faces >= 4) {  // in this order, and some of them once more in another kind
        FontFile found = font->file;
        // Before Hong Kong had one the file had four of each kind; those of Taiwan are nearest.
        const int last = font->faces % 5 == 0 || COOP_MUT("hong_kong_is_always_there") ? kHongKong : kTaiwan;
        found.face = std::min(of_china, last);
        return found;
    }
    if (hint == kOfAll && !COOP_MUT("one_file_for_all_countries")) {
        const Font* own = first(kOfCountry[of_china], true);
        if (!own && of_china == kHongKong) own = first(kOfCountry[kTaiwan], true);
        if (own) font = own;
    }
    if (!font) font = first(hint, false);
    return font ? std::optional(font->file) : std::nullopt;
}

}  // namespace coop::letters
