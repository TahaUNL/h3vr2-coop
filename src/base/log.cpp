#include "base/log.hpp"

#include <algorithm>
#include <cstdarg>
#include <cstdio>

#include "base/mutation.hpp"

namespace coop::log {

namespace detail {
Level g_min = Level::Debug;
}

namespace {

void to_stderr(Level level, const char* line) {
    static const char* names[] = {"D", "I", "W", "E"};
    std::fprintf(stderr, "%s %s\n", names[int(level)], line);
}
Sink g_sink = to_stderr;
Names g_names = nullptr;

bool is_digit(char c) { return c >= '0' && c <= '9'; }
bool is_letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }

/// "10.0.0.2" at the beginning of this: how long it is, else 0. A version that begins with 0 is none.
size_t address_at(std::string_view text) {
    size_t at = 0;
    for (int part = 0; part < 4; part++) {
        const size_t begin = at;
        int value = 0;
        while (at < text.size() && is_digit(text[at]) && at - begin < 3) value = value * 10 + (text[at++] - '0');
        if (at == begin || value > 255 || (part == 0 && value == 0)) return 0;
        if (part < 3 && (at == text.size() || text[at++] != '.')) return 0;
    }
    return at < text.size() && (is_digit(text[at]) || is_letter(text[at])) ? 0 : at;
}

/// One of the signs that stand for the drawn letters of a name in the texts of the game (game/letters): out of planes 4 to 13, in which Unicode has nothing.
bool is_drawn(std::string_view text) {
    const auto first = static_cast<unsigned char>(text[0]);
    return (first >= 0xF1 && first <= 0xF2) || (first == 0xF3 && text.size() > 1 && static_cast<unsigned char>(text[1]) < 0xA0);
}

/// What at this place of a text is nobody else's business by its looks. `size` 0: nothing is.
struct Look {
    size_t size = 0;
    const char* instead = "";
    bool is_path = false;
};
Look looks_private(std::string_view text, size_t at) {
    constexpr size_t kOfAnAccount = 14;  // digits: more than any other number has
    const char c = text[at], before = at == 0 ? ' ' : text[at - 1];
    const std::string_view rest = text.substr(at);
    const bool begins = !is_digit(before) && !is_letter(before) && before != '.';
    // A path can have blanks in it, so nobody can say where in the line it ends.
    const bool path = (c == '/' && (before == ' ' || before == '\'' || before == '"' || before == '(' || before == '=' || before == '[') && rest.size() > 1 && is_letter(rest[1])) ||
                      (begins && is_letter(c) && rest.size() > 2 && rest[1] == ':' && (rest[2] == '\\' || rest[2] == '/') && (rest.size() == 3 || rest[3] != '/'));
    if (path) return {std::min(rest.find('\n'), rest.size()), "(a path)", true};
    // The game calls its own things "extref://footlong.base/ItemDef_AK47": which one it was is all that such an exception says.
    if (rest.starts_with("://") && (!text.substr(0, at).ends_with("extref") || COOP_MUT("things_of_the_game_are_addresses"))) return {std::min(rest.find_first_of(" \n'\")"), rest.size()), "://…"};
    if (is_drawn(rest) && !COOP_MUT("drawn_letters_stay")) {
        size_t end = 0;
        while (end < rest.size() && is_drawn(rest.substr(end))) end = std::min(end + 4, rest.size());
        return {end, "(drawn letters)"};
    }
    if (is_digit(c) && begins) {
        if (const size_t n = address_at(rest)) return {n, "(an address)"};
        const size_t n = size_t(std::find_if_not(rest.begin(), rest.end(), is_digit) - rest.begin());
        if (n > kOfAnAccount) return {n, "(a long number)"};
    }
    return {};
}

}  // namespace

void set_sink(Sink sink) { g_sink = sink ? sink : to_stderr; }
void set_min_level(Level level) { detail::g_min = level; }
void set_names(Names names) { g_names = names; }

std::string plain(std::string_view text, By by) {
    if (COOP_MUT("foreign_texts_as_they_are")) return std::string(text);
    // A name can look like all of that ("Ben \\o/", "Ben 10.0.0.2"), so whoever knows the names sees the text as it is.
    const std::vector<Found> names = g_names ? g_names(text, by) : std::vector<Found>();
    std::string out;
    auto name = names.begin();
    for (size_t at = 0; at < text.size();) {
        while (name != names.end() && name->at < at) ++name;
        const Look look = looks_private(text, at);
        const bool named = name != names.end() && name->at == at;
        // Of a path nobody knows the end, so it is longer than any name; but a name that goes on like one is a part of it.
        const auto goes_on = [&] { return at + name->size < text.size() && (text[at + name->size] == '/' || text[at + name->size] == '\\'); };
        const bool is_name = named && (look.size == 0 || (!COOP_MUT("what_a_name_looks_like_counts_more") && (look.is_path ? !goes_on() : name->size >= look.size)));
        if (!is_name && look.size == 0) {
            out += text[at++];
            continue;
        }
        out += is_name ? name->instead : look.instead;
        // A name that begins in it and is longer goes along: half a name is one too.
        size_t end = at + (is_name ? name->size : look.size);
        for (auto n = name; n != names.end() && n->at < end; ++n) end = std::max(end, n->at + n->size);
        at = end;
    }
    return out;
}

void write(Level level, const char* format, ...) {
    if (!wanted(level)) return;
    char line[4000];  // an exception of the game with its stack; Android cuts not far behind that
    va_list args;
    va_start(args, format);
    std::vsnprintf(line, sizeof line, format, args);
    va_end(args);
    g_sink(level, line);
}

}  // namespace coop::log
