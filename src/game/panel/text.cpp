#include "game/panel/text.hpp"

#include <algorithm>
#include <string>
#include <vector>

#include "base/letters.hpp"
#include "base/mutation.hpp"
#include "base/types.hpp"

namespace coop::panel {

using letters::take;

namespace {

constexpr std::string_view kDots = "…";

/// How wide the letters of other scripts are in the fonts from which the game's texts take them (game/letters): one sign for each, in twentieths of the
/// font size, 0 to 9 and then a to z; a dot where nobody knows. Measured with lab/letters/widths.py.
struct Measured {
    u32 first;
    std::string_view widths;
};
constexpr Measured kMeasured[] = {
    {0xA0, "56abcc7bbf8ab89b9b77bbc7b78afgf9cccccchcbbbb8888dddddddbdddddcccaaaaaagabbbb5555bbbbbbbbbbbbbabacacacacacacacadcdbbbbbbbbbbbdadadadadbeb85858585"
     "85caa5caaa6a6a6a8a6dbdbdbgdbdbdbdbihc7c7c7b9b9b9b9b7b7b7dbdbdbdbdbdbhfcacb9b9b96cgececffafhecceddd9gdi56ea5aifcgdbiegceead86d6ddbffgadaddbbccaac"
     "69c6rplmhapjgca85dbdbdbdbdbdbcececkigcgceagcgcdb5rplgcldfccahgdbecececec6666gcgcf7f7fcfcb9b7b9fcfedcdaececgcgcgcgcea7e85iiefacdaacaefeeca5fcf7ea"},
    {0x370, "....77....7aaa6.....77e6gh8.g.ig5eeceedfg6eehfdgfe.ddegehf6ec9c5bccac99cc5aaca9cecad8bdbfg5bcbg.cbgkgcgdgcfad9dbgciheceaeedcfca9dca5g99ecfhecfff"
     "eeibfe66amlicfdfeeebeejdffcehfgfefddgefejjgieflfccb8cceacc9ceccbcaaahacbhhdfbbfbccc8ba565jhc9cacrdgdjfeaiehemidagegchdhdmihdoirdfab0000000fcebec"
     "a9b8ebjedac9c9c9fbfcidnigbfadacacaeajeebebecieie6jeececfcfcebhe5ececkiecgcgcjedadbfcfcgcgcgcfbdadadaebb8ifb8eaeaeckikhebkjligcfedaec......gcjf.."
     "................"},
    {0x5D0, "dc9cd67ee6bbbee68ecddbbcbfe.....bbb8d"},
    {0x1E00, "ececececfafcfcfcfcfcecececececd6gcfcfcfcfcfc6566eaeaeac5c5c5c5hhhhhhfcfcfcfcgcgcgcgcececf7f7f7f7eaeaeaeaead6d6d6d6fcfcfcfcfceaeahfhfhfjfjfeaeaea"
     "dadadac6fac5..d.cacacacacacacacacacacacabbbbbbbbbbbbbbbb8585dbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbcacacaca......"},
};

/// Others whose letters are of about the same width, nearly all of them no wider than this.
struct Script {
    u32 first, last;
    float letter;
};
constexpr Script kScripts[] = {
    {0x530, 0x58F, 0.9f}, {0x600, 0x8FF, 0.85f}, {0x900, 0x109F, 1.3f}, {0x10A0, 0x10FF, 0.85f}, {0x1200, 0x139F, 1.1f}, {0x1700, 0x1C8F, 1.3f}, {0xFF61, 0xFFDC, 0.52f},
};

float (*g_knows_words)(std::u32string_view) = nullptr;

/// In parts of the font size. Groups of letters of about the same width, each with that of its widest.
float width_of(u32 c) {
    struct Group {
        std::string_view letters;
        float width;
    };
    static constexpr Group groups[] = {
        {" 'ijl.,!:;[]()", 0.31f}, {"ft{}|r-", 0.36f}, {"I/\\\"", 0.42f}, {"zscvyxk*?aegLJ_o", 0.51f}, {"FTZESY$", 0.56f},
        {"PVXRBAKC#", 0.61f}, {"DUGOQHN&", 0.65f}, {"wMm", 0.80f}, {"@W%", 0.86f},
    };
    if (c < 0x80) {
        for (const Group& g : groups)
            if (g.letters.find(char(c)) != g.letters.npos) return g.width;
        return 0.55f;  // digits, signs, and the round and straight small letters
    }
    if (COOP_MUT("other_scripts_are_as_wide_as_ours")) return 0.55f;
    if (letters::is_begin(c) || c == letters::kEnd || letters::is_joiner(c)) return 0;
    if (c == 0x2022) return 0.38f;
    if (c == 0x2026) return 0.78f;
    if (c == 0x2039) return 0.31f;
    for (const Measured& m : kMeasured)
        if (c >= m.first && c - m.first < m.widths.size())
            if (const char w = m.widths[c - m.first]; w != '.') return float(w <= '9' ? w - '0' : w - 'a' + 10) / 20;
    const auto script = std::find_if(std::begin(kScripts), std::end(kScripts), [&](const Script& s) { return c >= s.first && c <= s.last; });
    if (letters::is_mark(c)) return 0;
    if (script != std::end(kScripts)) return script->letter;
    return letters::is_picture(c) ? 1.27f : 1.02f;  // Chinese, Japanese, Korean: as wide as they are high
}

/// Whoever has cut a name that keeps to itself has cut off its end.
std::string whole(std::string text) {
    int open = 0;
    for (std::string_view rest = text; !rest.empty();) {
        const u32 c = take(rest);
        open = std::max(0, open + (letters::is_begin(c) ? 1 : c == letters::kEnd ? -1 : 0));
    }
    for (; open > 0; open--) letters::put(text, letters::kEnd);
    return text;
}

}  // namespace

void ask_how_wide_words_are(float (*knows)(std::u32string_view word)) { g_knows_words = knows; }

float width(std::string_view text, float size) {
    float sum = 0;
    letters::each_part(text, [&](std::u32string_view part, bool is_word) {
        const float whole = is_word && g_knows_words ? g_knows_words(part) : -1;
        if (whole >= 0) sum += whole;
        else
            for (const u32 c : part) sum += width_of(c);
    });
    return sum * size;
}

std::string fit(std::string_view text, float room, float size) {
    if (width(text, size) <= room) return std::string(text);
    const float left = room - width(kDots, size);
    size_t end = 0;
    for (size_t at = 0; at < text.size(); end = at) {
        at += letters::first_sign(text.substr(at));
        // Measured from the beginning each time: an Arabic letter is wider when nothing comes behind it any more.
        if (width(text.substr(0, at), size) > left) break;
    }
    while (end > 0 && text[end - 1] == ' ') end--;
    return whole(std::string(text.substr(0, end)) + std::string(kDots));
}

std::string fit_end(std::string_view text, float room, float size) {
    if (width(text, size) <= room) return std::string(text);
    std::vector<u32> open;  // of what keeps to itself the beginning is gone
    while (!text.empty() && width(kDots, size) + width(text, size) > room) {
        std::string_view sign = text.substr(0, letters::first_sign(text));
        text.remove_prefix(sign.size());
        const u32 c = take(sign);
        if (letters::is_begin(c)) open.push_back(c);
        else if (c == letters::kEnd && !open.empty()) open.pop_back();
    }
    std::string out;
    for (const u32 c : open) letters::put(out, COOP_MUT("half_a_name_forgets_whose_it_is") ? letters::kBegin : c);
    return out += std::string(kDots) + std::string(text);
}

std::string wrap(std::string_view text, float room, float size, int lines) {
    std::string out;
    for (int line = 1;; line++) {
        while (text.starts_with(' ')) text.remove_prefix(1);
        if (line >= lines || width(text, size) <= room) return out + fit(text, room, size);
        size_t end = 0;
        for (size_t blank = text.find(' '); blank != text.npos && width(text.substr(0, blank), size) <= room; blank = text.find(' ', blank + 1)) end = blank;
        if (end == 0) return out + fit(text, room, size);  // one word that is too long
        out += text.substr(0, end);
        out += '\n';
        text.remove_prefix(end);
    }
}

int lines_of(std::string_view text) { return text.empty() ? 0 : 1 + int(std::count(text.begin(), text.end(), '\n')); }

int characters_of(std::string_view text) {
    int n = 0;
    for (; !text.empty(); n++) take(text);
    return n;
}

void drop_last(std::string& text) {
    if (text.empty()) return;
    size_t at = letters::last_sign(text);
    if (COOP_MUT("half_a_letter_is_deleted")) at = text.size() - 1;
    if (COOP_MUT("an_accent_is_a_letter"))
        for (at = text.size() - 1; at > 0 && (u8(text[at]) & 0xC0) == 0x80;) at--;
    text.resize(at);
    letters::drop_idle_joiners(text);
}

std::string plain(std::string_view text, letters::Shapes shapes) {
    std::string out;
    for (const char c : text) {
        if (c == '<' && !COOP_MUT("names_give_orders")) out += "‹";
        else out += c;
    }
    return letters::alone(out, shapes);
}

}  // namespace coop::panel
