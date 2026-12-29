#include "game/letters/text_data.hpp"

#include <cstring>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>

namespace coop::letters {

namespace {

using Bytes = std::vector<u8>;

template <class T>
void put(Bytes& to, T value) {
    const auto* from = reinterpret_cast<const u8*>(&value);
    to.insert(to.end(), from, from + sizeof(T));
}
template <class T>
void put_at(Bytes& to, size_t at, T value) {
    std::memcpy(&to[at], &value, sizeof(T));
}
void round_up(Bytes& to, size_t step) { to.resize((to.size() + step - 1) / step * step); }

/// What stands before every file: what is in it, and in which version of its format.
Bytes begin(std::string_view format, u8 version, u8 part = 0) {
    Bytes b;
    put<u16>(b, 32);  // this long, with what is empty at its end
    b.insert(b.end(), {0xDA, 0x27});
    put<u16>(b, 20);
    put<u16>(b, 0);
    b.insert(b.end(), {0, 0, 2, 0});  // the lowest byte first, ASCII, two bytes for a character
    b.insert(b.end(), format.begin(), format.end());
    b.insert(b.end(), {version, part, 0, 0});
    b.resize(32);
    return b;
}

/// Where a text may be broken: a machine that goes from letter to letter, and stops at the end of the text only.
Bytes breaks() {
    constexpr int kEveryLetter = 3, kKinds = 4;  // 1 is the end of a text and 2 its beginning
    Bytes b;
    // Once for each direction. A row: whether one may stop here, two that mean nothing here, and to which row each kind of letter leads.
    const auto table = [&] {
        for (const u32 head : {3u, u32(3 + kKinds), 0u, 1u, 4u}) put(b, head);  // rows, bytes in each, kinds of a dictionary, places to look ahead, a byte for each number
        for (const auto& row : {std::string_view("\0\0\0\0\0\0\0", 7), std::string_view("\0\0\0\0\0\0\2", 7), std::string_view("\1\0\0\0\0\0\2", 7)}) b.insert(b.end(), row.begin(), row.end());
        round_up(b, 8);
    };
    b.resize(80);
    const size_t there = b.size();
    table();
    const size_t back = b.size();
    table();
    // Of which kind a letter is: a list of pages, all of which are the first one.
    const size_t kinds = b.size();
    constexpr u32 kPages = 1024, kLetters = 132;
    put<u32>(b, 0x54726933);  // "Tri3"
    put<u16>(b, 2);           // a byte for each letter
    put<u16>(b, kPages);
    put<u16>(b, kLetters);
    put<u16>(b, 0x7FFF);
    put<u16>(b, 0);
    put<u16>(b, 0x10000 >> 9);  // from here on they are what the last but one says
    b.resize(b.size() + kPages * 2);
    b.resize(b.size() + kLetters, kEveryLetter);
    const size_t source = b.size();
    round_up(b, 4);
    b.insert(b.end(), {'.', ';', 0, 0});
    const size_t states = b.size();
    put<u32>(b, 1);  // one kind of end, which has the number 0
    put<u32>(b, 0);

    size_t at = 0;
    for (const size_t head : {size_t(0xB1A0), size_t(6), b.size(), size_t(kKinds), there, back - there, back, kinds - back, kinds, source - kinds, states - 4, size_t(2), states, size_t(8)}) put_at(b, 4 * at++, u32(head));
    Bytes file = begin("Brk ", 6);
    file.insert(file.end(), b.begin(), b.end());
    return file;
}

/// Which file has the breaks of which kind: a table with a table in it.
Bytes names() {
    constexpr std::string_view kKinds[] = {"grapheme", "line", "word"};
    Bytes b;
    const auto here = [&] { return u32(b.size() / 4); };
    b.resize(6 * 4);  // where the first table is, and five numbers about the whole
    u32 key[std::size(kKinds)], boundaries = u32(b.size());
    const auto name = [&](std::string_view text) { b.insert(b.end(), text.begin(), text.end()), b.push_back(0); };
    name("boundaries");
    for (size_t i = 0; i < std::size(kKinds); i++) key[i] = u32(b.size()), name(kKinds[i]);
    round_up(b, 4);
    const u32 keys_end = here();
    const u32 file = here();
    constexpr std::u16string_view kFile = u"no.brk";
    put<i32>(b, i32(kFile.size()));
    for (const char16_t c : kFile) put(b, c);
    put<u16>(b, 0);
    round_up(b, 4);
    constexpr u32 kTable = 2u << 28;
    const u32 inner = here();
    put<u16>(b, u16(std::size(kKinds)));
    for (const u32 k : key) put(b, u16(k));
    for (size_t i = 0; i < std::size(kKinds); i++) put(b, file);
    const u32 outer = here();
    put<u16>(b, 1);
    put<u16>(b, u16(boundaries));
    put(b, kTable | inner);
    put_at(b, 0, kTable | outer);
    size_t at = 1;
    for (const u32 head : {5u, keys_end, here(), here(), u32(std::size(kKinds))}) put_at(b, 4 * at++, head);
    Bytes whole = begin("ResB", 1, 1);
    whole.insert(whole.end(), b.begin(), b.end());
    return whole;
}

}  // namespace

std::vector<u8> text_data() {
    const Bytes files[] = {breaks(), names()};
    constexpr std::string_view kNames[] = {"no.brk", "root.res"};
    // Every version of ICU asks for its own files by a name with its number, and nobody outside of the engine knows which one it has. So these are there for all.
    constexpr int kFirst = 70, kLast = 89;
    std::vector<std::pair<std::string, size_t>> list;  // in the order of the alphabet
    for (int version = kFirst; version <= kLast; version++)
        for (size_t i = 0; i < std::size(files); i++) list.push_back({"icudt" + std::to_string(version) + "l/brkitr/" + std::string(kNames[i]), i});
    Bytes b;
    put<u32>(b, u32(list.size()));
    b.resize(4 + 8 * list.size());
    for (size_t i = 0; i < list.size(); i++) {
        put_at(b, 4 + 8 * i, u32(b.size()));
        b.insert(b.end(), list[i].first.begin(), list[i].first.end());
        b.push_back(0);
    }
    for (size_t file = 0; file < std::size(files); file++) {
        round_up(b, 16);
        for (size_t i = 0; i < list.size(); i++)
            if (list[i].second == file) put_at(b, 8 + 8 * i, u32(b.size()));
        b.insert(b.end(), files[file].begin(), files[file].end());
    }
    Bytes whole = begin("CmnD", 1);
    whole.insert(whole.end(), b.begin(), b.end());
    return whole;
}

}  // namespace coop::letters
