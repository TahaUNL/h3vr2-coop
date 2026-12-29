// Names from everywhere: what is one sign, what is the capital of what, and in which order they are seen.
#include "base/letters.hpp"

#include <cstdio>
#include <iterator>
#include <utility>
#include <vector>

#include "testing.hpp"

using namespace coop;
using namespace coop::letters;

namespace {

/// The text in its signs, with a bar between them.
std::string signs(std::string_view text) {
    std::string out;
    while (!text.empty()) {
        const size_t n = first_sign(text);
        out += (out.empty() ? "" : "|") + std::string(text.substr(0, n));
        text.remove_prefix(n);
    }
    return out;
}

/// In numbers, for what an editor would show in another order than it stands there.
std::string numbers(std::string_view text) {
    std::string out;
    while (!text.empty()) {
        char one[16];
        std::snprintf(one, sizeof one, "%s%04X", out.empty() ? "" : " ", take(text));
        out += one;
    }
    return out;
}
std::string named(std::string_view name, const char* rest) { return alone(name) + rest; }

/// A shaper that only shows what it gets: "<" and ">" around the word as it is written.
bool in_brackets(std::u32string_view word, std::u32string& seen) {
    seen = U"<" + std::u32string(word) + U">";
    return true;
}
/// The words of a text that a shaper gets, with a bar between them.
std::string words(std::string_view text) {
    std::string out;
    each_part(text, [&](std::u32string_view part, bool is_word) {
        if (is_word && !out.empty()) out += "|";
        for (const u32 c : part)
            if (is_word) put(out, c);
    });
    return out;
}

}  // namespace

TEST(Letters_ThereAndBack) {
    for (const std::string text : {"Ada", "Zoë", "你好", "😀", "\u007F\u0080\u07FF\u0800\uFFFF\U00010000\U0010FFFF"}) {
        std::string back;
        for (std::string_view rest = text; !rest.empty();) put(back, take(rest));
        CHECK_EQ(back, text);
    }
    // What is not valid is one sign for each byte that cannot begin or go on: too short, too long, half of a pair, beyond the end.
    for (const auto& [broken, count] : {std::pair{"\xC3", 1}, {"\x80\x80", 2}, {"\xC0\xAF", 2}, {"\xE2\x82", 1}, {"\xED\xA0\x80", 1}, {"\xF5\x80\x80\x80", 4}, {"\xFF", 1}}) {
        int n = 0;
        for (std::string_view rest = broken; !rest.empty(); n++) CHECK_EQ(take(rest), 0xFFFDu);
        CHECK_EQ(n, count);
    }
}

TEST(Letters_WhatIsOneSign) {
    for (const char* text : {
             "A|d|a", "Z|o|e\u0308", "N|e\u0302\u0301|m", "ส|ม|ช|า|ย", "ที่|นี่", "प्रि|या", "हि|न्दी", "ক|ম", "김|민", "\u1112\u1161\u11AB|\u1112", "מֹ|ש", "مُ|ح", "👍🏽|👍", "🇧🇷|🇨🇭|🇨", "👨\u200D👩\u200D👧|👨", "❤\uFE0F|❤", "1\uFE0F\u20E3|1", "น้ำ|ฝ|น", "ຄຳ|ດີ",
         }) {
        std::string whole = text;
        std::erase(whole, '|');
        CHECK_EQ(signs(whole), std::string(text));
        const std::string marked = text;
        CHECK_EQ(whole.substr(last_sign(whole)), marked.substr(marked.rfind('|') + 1));
    }
    CHECK(first_sign("") == 0 && last_sign("") == 0);
}

/// Never in the middle of a sign, and never wider than so many letters.
TEST(Letters_Cut) {
    CHECK_EQ(cut("Maximilian", 10), std::string("Maximilian"));
    CHECK_EQ(cut("Maximilian", 9), std::string("Maximilia…"));
    CHECK_EQ(cut("Дмитрий Александрович", 12), std::string("Дмитрий Алек…"));
    CHECK_EQ(cut("王小明王小明王小明", 12), std::string("王小明王小明…"));
    CHECK_EQ(cut("Zoe\u0308e\u0301", 3), std::string("Zoe\u0308…"));
    CHECK_EQ(cut("👨\u200D👩👨\u200D👩", 3), std::string("👨\u200D👩…"));
    CHECK_EQ(cut("น้ำฝน", 1), std::string("น้ำ…"));  // half of the am stands above its letter
    CHECK_EQ(cut("", 3), std::string());
}

TEST(Letters_Capitals) {
    const std::pair<const char*, const char*> same[] = {
        {"ZOÉ ÞÓRÐUR", "zoé þórður"}, {"ŁUKASZ ŻÓŁĆ", "łukasz żółć"}, {"NGUYỄN THỊ ÁNH", "nguyễn thị ánh"}, {"ДМИТРИЙ ЁЖ ЇЖАК ҐАЛА", "дмитрий ёж їжак ґала"}, {"ΕΛΕΝΗ ΣΤΑΥΡΟΣ", "Ελένη Σταύρος"},
        {"ԱՐԱՄ", "արամ"}, {"ŽŇŐ ŸŠ", "žňő ÿš"}, {"IĞDIR İĞDIR", "ığdır iğdır"}, {"ＡＤＡ", "ａｄａ"}, {"ƏLİ", "əli"},
    };
    const auto all_small = [](std::string_view text) {
        std::string out;
        while (!text.empty()) put(out, small(take(text)));
        return out;
    };
    for (const auto& [a, b] : same) CHECK_MSG(all_small(a) == all_small(b), "%s and %s: %s, %s", a, b, all_small(a).c_str(), all_small(b).c_str());
    for (const char* other : {"王小明", "محمد", "דניאל", "สมชาย", "गौरव", "김민준", "😀", "@[`{", "×÷"}) CHECK_EQ(all_small(other), std::string(other));
    // A small letter is its own small one, in every script.
    for (u32 c = 0; c < 0x20000; c++) CHECK_MSG(small(small(c)) == small(c), "U+%04X", c);
    // And one that is made large for a message is the same letter still.
    CHECK(capital(0x561) == 0x531 && capital(0x586) == 0x556 && capital(0x587) == 0x587 && capital(0x10D0) == 0x10D0);
    for (u32 c = 0; c < 0x20000; c++) CHECK_MSG(small(capital(c)) == small(c), "U+%04X", c);
}

TEST(Letters_JoinersThatMeanSomething) {
    CHECK(has_a_meaning(0x6CC, kApart, 0x631) && has_a_meaning(0x915, kTogether, 0) && has_a_meaning(0x1F468, kTogether, 0x1F469) && has_a_meaning(0xFE0F, kTogether, 0x1F525));
    CHECK(has_a_meaning(0x2764, 0xFE0F, 0) && has_a_meaning('1', 0xFE0F, 0x20E3));
    CHECK(has_a_meaning(0x1837, kLastApart, 0x1820) && has_a_meaning(0x180B, kLastApart, 0x1820) && !has_a_meaning(0x1837, kLastApart, 0) && !has_a_meaning('A', kLastApart, 'a'));  // Mongolian
    CHECK(!has_a_meaning('A', kApart, 'B') && !has_a_meaning('A', kTogether, 'B') && !has_a_meaning('A', 0xFE0F, 'B') && !has_a_meaning('1', 0xFE0F, '2') && !has_a_meaning(0x6CC, kApart, 0));
}

/// England, Scotland and Wales: at most six letters that nobody sees, and their end.
TEST(Letters_WhichPartOfACountry) {
    CHECK_EQ(which_part("\U000E0067\U000E0062\U000E0065\U000E006E\U000E0067\U000E007F Ada"), size_t(24));
    CHECK_EQ(which_part("\U000E0061\U000E0061\U000E0061\U000E0061\U000E0061\U000E0061\U000E007F"), size_t(28));
    for (const char* none : {"", "Ada", "\U000E007F", "\U000E0067\U000E0062", "\U000E0067 \U000E007F", "\U000E0067\U000E0041\U000E007F", "\U000E0061\U000E0061\U000E0061\U000E0061\U000E0061\U000E0061\U000E0061\U000E007F"})
        CHECK_EQ(which_part(none), size_t(0));
}

/// Nothing changes where one letter behind the other is right already. Only signs of China keep to themselves in a sentence, because of their shapes.
TEST(Letters_FromTheLeftAsTheyAre) {
    for (const char* name : {"", "Ada (2) - 100%", "Zoë", "Дмитрий Ёж", "Ελένη Σταύρου", "佐藤 さくら", "さくら", "김민준", "სანდრო", "Ada 🎯🇨🇭", "Zoe\u0308"}) {
        CHECK_EQ(as_seen(name), std::string(name));
        CHECK_EQ(alone(name), name[0] == '\xE4' ? "\u2068" + std::string(name) + "\u2069" : std::string(name));
        CHECK_EQ(as_seen(named(name, " 7 (a)")), name + std::string(" 7 (a)"));
    }
}

/// What is said about the signs of China goes along with a name that has some, and is as little to be seen as what sets it apart.
TEST(Letters_WhoseShapesAreSaid) {
    const std::pair<Shapes, std::string_view> all[] = {{Shapes::Unsaid, ""}, {Shapes::Japan, "japan"}, {Shapes::Korea, "korea"}, {Shapes::China, "china"}, {Shapes::Taiwan, "taiwan"}, {Shapes::HongKong, "hongkong"}};
    for (const auto& [shapes, word] : all) {
        CHECK(word_for(shapes) == word && shapes_from(word) == shapes && shapes_from(u8(shapes)) == shapes && said_by(begin_of(shapes)) == shapes && is_begin(begin_of(shapes)));
        std::string begin;
        put(begin, begin_of(shapes));
        for (const char* name : {"直", "佐藤 さくら", "محمد"}) {
            CHECK_EQ(alone(name, shapes), begin + name + "\u2069");
            CHECK_EQ(alone(alone(name, shapes)), alone(name, shapes));
            CHECK_EQ(alone(Name{name, shapes}), alone(name, shapes));
            CHECK_EQ(as_seen(alone(name, shapes)), as_seen(name));
            CHECK_EQ(as_seen(alone(name, shapes) + " 7, " + alone("Ada", shapes)), as_seen(alone(name) + " 7, Ada"));
        }
        for (const char* name : {"", "Ada", "さくら", "김민준", "Zoë 1"}) CHECK_EQ(alone(name, shapes), std::string(name));
    }
    for (const char* none : {"Japan", "jp", "ja", "hong kong", "japan ", "-", "1"}) CHECK_MSG(shapes_from(none) == Shapes::Unsaid, "%s", none);
    for (const int none : {6, 7, 255}) CHECK(shapes_from(u8(none)) == Shapes::Unsaid);
    for (const u32 none : {0x2067u, 0x2069u, 0xFFF0u, 0xFFF6u, 0xFFFDu, 0x76F4u}) CHECK(!is_begin(none));
    CHECK_EQ(as_written(alone("直", Shapes::Japan) + " and " + alone("محمد") + " <1>"), std::string("直 and محمد <1>"));
    CHECK(as_written("").empty() && as_written("Zoë\xE2") == "Zoë\xE2");
    for (const char* name : {"直", "直2", "Ada 直", "㐀", "𠀀"}) CHECK(still_said(name, Shapes::Japan) == Shapes::Japan && still_said(name, Shapes::Unsaid) == Shapes::Unsaid);
    for (const char* name : {"", "2", "Ada", "さくら", "㈱。", "김"}) CHECK_MSG(still_said(name, Shapes::Japan) == Shapes::Unsaid, "%s", name);
    for (const u32 c : {0x3001u, 0x3002u, 0xFF0Cu, 0xFF01u, 0xFF1Fu, 0x3232u, 0x337Fu}) CHECK(goes_with_china(c) && !is_of_china(c));
    for (const u32 c : {0x76F4u, 0x3042u, 0x3005u, 0x3297u, 0xFF21u, 0xFF1Cu, u32(','), 0x300Cu}) CHECK_MSG(!goes_with_china(c), "U+%04X", c);
    // A line with two of them is not one of them.
    const std::string two = alone("直", Shapes::Japan) + alone("直", Shapes::Taiwan);
    CHECK_EQ(alone(two), "\u2068" + two + "\u2069");
}

/// The last letter stands on the left. Without a shaper each letter stands by itself, with its marks before it: they are painted over what comes behind them.
TEST(Letters_FromTheRight) {
    CHECK_EQ(numbers(as_seen("דניאל")), std::string("05DC 05D0 05D9 05E0 05D3"));
    CHECK_EQ(numbers(as_seen("محمد")), std::string("062F 0645 062D 0645"));
    CHECK_EQ(numbers(as_seen("مُحَ")), std::string("064E 062D 064F 0645"));
    CHECK_EQ(numbers(as_seen("علی\u200Cرضا")), std::string("0627 0636 0631 06CC 0644 0639"));
}

/// What has to go through a shaper as a whole: letters of one script with their marks and joiners. No blanks, no numbers, no signs, nothing of Europe or China.
TEST(Letters_WordsForTheShaper) {
    for (const auto& [text, wanted] : {std::pair{"محمد علي", "محمد|علي"}, {"مُحَمَّد 12", "مُحَمَّد"}, {"علی\u200Cرضا", "علی\u200Cرضا"}, {"محمد١٢", "محمد"}, {"بسم-الله!", "بسم|الله"}, {"Ada محمد-7", "محمد"}, {"پښتو ݢ ﷲ", "پښتو|ݢ|ﷲ"},
                                       {"שְׁלֹמֹה דוד", "שְׁלֹמֹה|דוד"}, {"محمדוד", "محم|דוד"}, {"प्रिया शर्मा", "प्रिया|शर्मा"}, {"क्\u200Dष", "क्\u200Dष"}, {"รักไทย", "รักไทย"}, {"ไทยລາວ", "ไทย|ລາວ"}, {"မြတ်", "မြတ်"}, {"བཀྲ་ཤིས", "བཀྲ་ཤིས"},
                                       {"𞤀𞤣𞤤𞤢𞤥", "𞤀𞤣𞤤𞤢𞤥"}, {"አበበ", "አበበ"}, {"Zoe\u0308 e\u0301", ""}, {"გიორგი Արամ Дмитрий", "გიორგი|Արամ"}, {"ᲒᲘორგი ᏍᏏꮙꮿ", "ᲒᲘორგი|ᏍᏏꮙꮿ"}, {"ᠰᠠᠷ\u180Eᠠ", "ᠰᠠᠷ\u180Eᠠ"}, {"\u06DEAda محمد\uFD3F 7", "\u06DE|محمد|\uFD3F"}, {"佐藤 さくら 김민준", ""}, {"\u1112\u1161\u11AB", ""}})
        CHECK_MSG(words(text) == wanted, "%s: %s", text, words(text).c_str());
    // Pictures: only those of several. A flag has two halves, a third one is no part of it.
    for (const auto& [text, wanted] : {std::pair{"🎯🔥", ""}, {"👨\u200D🚀👩", "👨\u200D🚀"}, {"👍🏽👍", "👍🏽"}, {"🇨🇭🇧🇷", "🇨🇭|🇧🇷"}, {"🇨🇭🇧", "🇨🇭"}, {"1\uFE0F\u20E3 1", "1\uFE0F\u20E3"}, {"❤\uFE0F", "❤\uFE0F"}, {"🏴\U000E0067\U000E0062\U000E0065\U000E007F!", "🏴\U000E0067\U000E0062\U000E0065\U000E007F"}})
        CHECK_MSG(words(text) == wanted, "%s: %s", text, words(text).c_str());
    // Nothing of a text is lost on the way.
    std::string all;
    each_part("Ada محمد 👍🏽 (1)", [&](std::u32string_view part, bool) {
        for (const u32 c : part) put(all, c);
    });
    CHECK_EQ(all, std::string("Ada محمد 👍🏽 (1)"));
}

/// A word that has been shaped stands where the text has it, and is not turned round any more.
TEST(Letters_ShapedWordsInTheirPlace) {
    for (const auto& [text, wanted] : {std::pair{"محمد علي", "<علي>\u00A0<محمد>"}, {"محمد 12", "12\u00A0<محمد>"}, {"Ada محمد علي 7", "Ada 7\u00A0<علي>\u00A0<محمد>"}, {"(محمد)", "(<محمد>)"}, {"प्रिया शर्मा", "<प्रिया> <शर्मा>"},
                                       {"Ada प्रि 7", "Ada <प्रि> 7"}, {"محمد 👍🏽", "<👍🏽>\u00A0<محمد>"}, {"د 🇨🇭", "<🇨🇭>\u00A0<د>"}, {"محمد\nعلي", "<محمد>\n<علي>"}, {"सा\u200Cथ", "<सा\u200Cथ>"}})
        CHECK_MSG(as_seen(text, in_brackets) == wanted, "%s: %s", text, as_seen(text, in_brackets).c_str());
    CHECK_EQ(as_seen(named("محمد 7", " has joined."), in_brackets), std::string("7\u00A0<محمد> has joined."));
    // A shaper that cannot do it is as good as none.
    CHECK_EQ(as_seen("محمد", [](std::u32string_view, std::u32string&) { return false; }), as_seen("محمد"));
}

/// Two directions in one name, by the rules of Unicode.
TEST(Letters_BothDirections) {
    CHECK_EQ(numbers(as_seen("אב 12")), std::string("0031 0032 00A0 05D1 05D0"));                      // a number behind the name is on its left, and reads from the left
    CHECK_EQ(numbers(as_seen("אב12")), std::string("0031 0032 05D1 05D0"));
    CHECK_EQ(numbers(as_seen("אב (Dan)")), std::string("0028 0044 0061 006E 0029 00A0 05D1 05D0"));    // brackets look the other way
    CHECK_EQ(numbers(as_seen("אב-1.5")), std::string("0031 002E 0035 002D 05D1 05D0"));
    CHECK_EQ(numbers(as_seen("Dan אב גד")), std::string("0044 0061 006E 0020 05D3 05D2 00A0 05D1 05D0"));
    CHECK_EQ(numbers(as_seen("Dan (אב)")), std::string("0044 0061 006E 0020 0028 05D1 05D0 0029"));
    CHECK_EQ(numbers(as_seen("🎯אב")), std::string("05D1 05D0 1F3AF"));
    CHECK_EQ(numbers(as_seen("א👩🏽\u200D🚀👍🏽")), std::string("1F44D 1F3FD 1F469 1F3FD 1F680 05D0"));  // a picture of several is not turned round
    CHECK_EQ(numbers(as_seen("א 🇨🇭")), std::string("1F1E8 1F1ED 00A0 05D0"));                            // nor is a flag
}

/// The ornaments of Arabic have no direction of their own, and its brackets are not turned round. As a browser shows them.
TEST(Letters_OrnamentsHaveNoDirection) {
    for (const char* name : {"\u06DE Ahmed Pro", "\u06DEAhmed\u06DE 7", "\u06E9Ahmed\u06E9", "\uFD3EAhmed\uFD3F", "\uFDFD Ada", "\u06DDAhmed\u06DD", "\u07F7 Ada"}) CHECK_EQ(numbers(as_seen(name)), numbers(name));
    CHECK_EQ(numbers(as_seen("\uFD3Eمح\uFD3F")), std::string("FD3F 062D 0645 FD3E"));
    CHECK_EQ(numbers(as_seen("\u06DE مح Ada")), std::string("0041 0064 0061 00A0 062D 0645 00A0 06DE"));
    CHECK_EQ(numbers(as_seen(named("\uFD3Eمح\uFD3F", " has joined."))), std::string("FD3F 062D 0645 FD3E 0020 0068 0061 0073 0020 006A 006F 0069 006E 0065 0064 002E"));
}

/// Behind Hebrew letters a number keeps the signs around it on their side, behind Arabic ones it does not. As a browser and Windows show them.
TEST(Letters_SignsBesideANumber) {
    CHECK_EQ(numbers(as_seen("אב #1")), std::string("0023 0031 00A0 05D1 05D0"));
    CHECK_EQ(numbers(as_seen("אב 10%")), std::string("0031 0030 0025 00A0 05D1 05D0"));
    CHECK_EQ(numbers(as_seen("אב ##1$$")), std::string("0023 0023 0031 0024 0024 00A0 05D1 05D0"));
    CHECK_EQ(numbers(as_seen("אב 1-5")), std::string("0031 002D 0035 00A0 05D1 05D0"));
    CHECK_EQ(numbers(as_seen("رد 10%")), std::string("0025 0031 0030 00A0 062F 0631"));
    CHECK_EQ(numbers(as_seen("رد 1-5")), std::string("0035 002D 0031 00A0 062F 0631"));
    CHECK_EQ(numbers(as_seen("رد 1.5")), std::string("0031 002E 0035 00A0 062F 0631"));
    CHECK_EQ(numbers(as_seen("רד رد אב 10%")), std::string("0031 0030 0025 00A0 05D1 05D0 00A0 062F 0631 00A0 05D3 05E8"));  // the last letter before it counts
}

/// Two brackets belong together, whatever is in them and behind them.
TEST(Letters_BracketsArePairs) {
    CHECK_EQ(numbers(as_seen("D (אב) 7")), std::string("0044 0020 0028 05D1 05D0 0029 0020 0037"));
    CHECK_EQ(numbers(as_seen("אב (a) b")), std::string("0062 00A0 0028 0061 0029 00A0 05D1 05D0"));
    CHECK_EQ(numbers(as_seen("אב (a) [ג]")), std::string("005B 05D2 005D 00A0 0028 0061 0029 00A0 05D1 05D0"));
    CHECK_EQ(numbers(as_seen("D [(אב) 1] 7")), std::string("0044 0020 005B 0028 05D1 05D0 0029 0020 0031 005D 0020 0037"));
    CHECK_EQ(numbers(as_seen("D (אב")), std::string("0044 0020 0028 05D1 05D0"));  // one without the other
    CHECK_EQ(numbers(as_seen("אב)(")), std::string("0029 0028 05D1 05D0"));
}

/// "<" is taken out of names, because the game's texts take it for a command. The other one turned round is none.
TEST(Letters_AMirrorGivesNoOrders) {
    CHECK_EQ(numbers(as_seen("אs>x>ב")), std::string("05D1 2039 0073 003E 0078 05D0"));
    for (const char* name : {"אsize=900>x>ב", "א noparse>x>ב", "אب>", "א>", "رد>x>رد", "א (>) ב", "\u2068א>\u2069>ב"}) CHECK_MSG(as_seen(name).find('<') == std::string::npos, "%s: %s", name, numbers(as_seen(name)).c_str());
}

/// In a sentence a name has the direction that it has alone, and the sentence keeps its own.
TEST(Letters_ANameInASentence) {
    CHECK_EQ(numbers(as_seen(named("אב", " 25 ms"))), std::string("05D1 05D0 0020 0032 0035 0020 006D 0073"));
    CHECK_EQ(numbers(as_seen(named("אב 1", " is here."))), std::string("0031 00A0 05D1 05D0 0020 0069 0073 0020 0068 0065 0072 0065 002E"));
    CHECK_EQ(numbers(as_seen("X: " + alone("אב") + ", " + alone("גד"))), std::string("0058 003A 0020 05D1 05D0 002C 0020 05D3 05D2"));
    CHECK_EQ(numbers(as_seen(alone("אב") + " " + alone("Dan ג"))), std::string("05D1 05D0 0020 0044 0061 006E 0020 05D2"));
    // Somebody has set the whole sentence apart once more, and somebody has cut it.
    CHECK_EQ(numbers(as_seen(alone(named("אב", " 1")))), std::string("05D1 05D0 0020 0031"));
    CHECK_EQ(numbers(as_seen("\u2068אב…")), std::string("2026 05D1 05D0"));
    CHECK_EQ(numbers(as_seen("אב\u2069 1")), std::string("0031 00A0 05D1 05D0"));
    // A line that ends in the middle of a name: each half has its own beginning on the right.
    CHECK_EQ(numbers(as_seen("X \u2068אב\nגד\u2069 1")), std::string("0058 0020 05D1 05D0 000A 05D3 05D2 0020 0031"));
}

TEST(Letters_KoreanInPieces) {
    CHECK_EQ(as_seen("\u1112\u1161\u11AB\u1100\u1173\u11AF"), std::string("한글"));
    CHECK_EQ(as_seen("\u1112\u1161\u1112"), std::string("하\u1112"));
}

/// What joins or parts letters is for the shaper. Without one nobody sees it.
TEST(Letters_JoinersAreNotSeen) {
    CHECK_EQ(numbers(as_seen("👨\u200D👩")), std::string("1F468 1F469"));
    CHECK_EQ(numbers(as_seen("क\u200Dष")), std::string("0915 0937"));
    CHECK_EQ(numbers(as_seen("सा\u200Cथ")), std::string("0938 093E 0925"));
    CHECK_EQ(numbers(as_seen("\u200Dא\u200C")), std::string("05D0"));
    CHECK_EQ(numbers(as_seen("ᠷ\u180Eᠠ")), std::string("1837 1820"));
}

/// Whatever people write, nothing breaks, every letter of it is still there, and what is set apart is gone.
TEST(Letters_AnythingAtAll) {
    const u32 some[] = {'a', 'B', ' ', '1', '.', '(', ')', '%', '-', '\n', 0x5D0, 0x5D1, 0x5B8, 0x628, 0x644, 0x627, 0x64E, 0x661, 0x930, 0x94D, 0x93F, 0x915, 0xE33, 0xE49, 0x200D, 0x200C, 0x2068, 0x2069, 0xFFF1, 0xFFF5, 0x1F468, 0x1F1E8, 0x4F60, 0x1112, 0x1161, 0x9CB, 0xFE0F, 0x6DE, 0xFD3E, 0x180E, 0x1820};
    u32 dice = 1;
    for (int round = 0; round < 20000; round++) {
        std::string text;
        for (int i = 0, n = 1 + round % 12; i < n; i++) {
            dice = dice * 1664525 + 1013904223;
            put(text, some[(dice >> 8) % std::size(some)]);
        }
        const std::string seen = as_seen(text, round % 2 ? Shape(in_brackets) : Shape());
        CHECK_MSG(seen.find("\u2068") == seen.npos && seen.find("\u2069") == seen.npos && seen.find("\uFFF1") == seen.npos && seen.find("\uFFF5") == seen.npos, "%s", numbers(text).c_str());
        const auto count = [](std::string_view t, u32 c) {
            int n = 0;
            while (!t.empty()) n += take(t) == c;
            return n;
        };
        for (const u32 c : {u32('a'), u32('1'), u32('\n'), 0x5D0u, 0x5B8u, 0x4F60u, 0x1F468u, 0x93Fu}) CHECK_MSG(count(text, c) == count(seen, c), "U+%04X: %s became %s", c, numbers(text).c_str(), numbers(seen).c_str());
        size_t all = 0;
        for (std::string_view rest = text; !rest.empty(); rest.remove_prefix(first_sign(rest))) all += first_sign(rest);
        CHECK(all == text.size());
    }
}
