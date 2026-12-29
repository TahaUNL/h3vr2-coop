#include "net/names.hpp"

#include <algorithm>

#include "base/letters.hpp"
#include "base/mutation.hpp"

namespace coop::net {

namespace {

bool is_blank(u32 c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == 0xA0 || c == 0x1680 || (c >= 0x2000 && c <= 0x200A) || c == 0x2028 ||
           c == 0x2029 || c == 0x202F || c == 0x205F || c == 0x3000;
}

bool is_invisible(u32 c) {
    return c < 0x20 || (c >= 0x7F && c < 0xA0) || c == 0xAD || c == 0x61C || c == 0x115F || c == 0x1160 || c == 0x180E || c == 0x3164 ||
           (c >= 0x200B && c <= 0x200F) || (c >= 0x202A && c <= 0x202E) || (c >= 0x2060 && c <= 0x206F) || (c >= 0xFE00 && c <= 0xFE0F) ||
           c == 0xFEFF || c == 0xFFA0 || (c >= 0xFFF0 && c <= 0xFFFB) || (c >= 0xE0000 && c <= 0xE0FFF) || (c & 0xFFFE) == 0xFFFE;
}

/// The game's texts take a backslash for the beginning of a command, "\n" or "\u003C", and cannot be told to leave all of them alone.
u32 without_command(u32 c) { return c == '\\' && !COOP_MUT("a_backslash_gives_orders") ? '/' : c; }

constexpr u32 kBlackFlag = 0x1F3F4;

/// More than any language needs. Somebody could build a tower of them, over what stands above his name.
constexpr int kMostMarks = 4;

int characters_in(std::string_view text) {
    return int(std::count_if(text.begin(), text.end(), [](char c) { return (u8(c) & 0xC0) != 0x80; }));
}
/// How many bytes so many characters have.
size_t bytes_of(std::string_view text, int characters) {
    const size_t all = text.size();
    while (characters-- > 0 && !text.empty()) letters::take(text);
    return all - text.size();
}

}  // namespace

std::string clean_name(std::string_view name, std::string_view otherwise) {
    if (COOP_MUT("name_as_it_comes")) return std::string(name);
    std::string out;
    u32 last = 0;
    bool blank = false;
    int marks = 0;  // on the last letter
    while (!name.empty()) {
        const u32 c = letters::take(name);
        if (is_blank(c)) {
            blank = !out.empty();
            continue;
        }
        if (is_invisible(c)) {
            // Some of them say how the letters beside them look.
            std::string_view rest = name;
            const u32 after = rest.empty() ? 0 : letters::take(rest);
            if (blank || !last || !letters::has_a_meaning(last, c, after) || COOP_MUT("joiners_go")) continue;
            if (marks >= kMostMarks && letters::piles_up(after)) continue;  // that one goes, and the joiner would be left behind
        }
        // A joiner between two marks begins no new letter.
        if (!letters::is_joiner(c) || COOP_MUT("a_joiner_is_a_letter")) marks = letters::piles_up(c) ? marks + 1 : 0;
        if (marks > kMostMarks && !COOP_MUT("marks_pile_up")) continue;
        if (blank) out += ' ';
        blank = false;
        last = without_command(c);
        letters::put(out, last);
        if (last != kBlackFlag || COOP_MUT("a_part_of_a_country_is_nothing")) continue;
        const size_t part = letters::which_part(name);
        out += name.substr(0, part);
        name.remove_prefix(part);
    }
    // Whole signs only, unless one alone is longer than a name can be.
    size_t end = 0;
    for (int count = 0; end < out.size();) {
        const size_t n = letters::first_sign(std::string_view(out).substr(end));
        count += characters_in(std::string_view(out).substr(end, n));
        if (count > kMaxNameCharacters && end > 0) break;
        end += n;
        if (count >= kMaxNameCharacters) break;
    }
    if (characters_in(std::string_view(out).substr(0, end)) > kMaxNameCharacters) end = bytes_of(out, kMaxNameCharacters);
    out.resize(end);
    letters::drop_idle_joiners(out);
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out.empty() ? std::string(otherwise) : out;
}

bool same_letters(std::string_view a, std::string_view b) {
    while (!a.empty() && !b.empty())
        if (letters::small(letters::take(a)) != letters::small(letters::take(b))) return false;
    return a.empty() && b.empty();
}

std::string clean_version(std::string_view version, size_t max) {
    std::string out;
    for (const char c : version)
        if (c >= ' ' && c <= '~' && out.size() < max) out += char(without_command(u32(c)));
    return out;
}

std::string short_name(std::string_view name, letters::Shapes shapes) { return letters::called(letters::cut(name, 16), shapes); }

}  // namespace coop::net
