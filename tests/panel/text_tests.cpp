// Texts that are cut or broken into lines where they must be; the queue of messages.
#include <algorithm>
#include <cmath>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include "base/letters.hpp"
#include "game/panel/text.hpp"
#include "game/panel/toasts.hpp"
#include "net/names.hpp"
#include "net/random.hpp"
#include "testing.hpp"

using namespace coop::panel;
namespace letters = coop::letters;

TEST(Text_WidthsAreSensible) {
    CHECK_EQ(width("", 4), 0.0f);
    CHECK_IN_RANGE(width("Clear Empty Mags", 4), 30, 34);  // fits on its button in the game: 44
    CHECK(width("iiii", 4) < width("mmmm", 4) && width("ab", 8) == 2 * width("ab", 4));
    CHECK(width("\xFF\xC3", 1) > 0);  // broken text has a width too
    // Measured in the font of the wrist menu; a little more here, never less.
    for (const auto& [text, real] : {std::pair{"Join by address", 6.492f}, {"Hanna", 2.688f}, {"(a)", 1.103f}, {"ÇĞİÖŞÜ", 3.387f}, {"çğıöşü", 2.672f}})
        CHECK_MSG(width(text, 1) >= real && width(text, 1) < real * 1.15f, "%s: %.3f", text, width(text, 1));
}

/// The names that lab/letters has laid out with the game's own text code and its fonts, in parts of the font size.
TEST(Text_WidthsOfAllScripts) {
    for (const auto& [text, real] : {std::pair{"Zoë Müller", 4.381f}, {"Łukasz Żółć", 4.857f}, {"Işıl Çağrı", 3.690f}, {"Nguyễn Thị Ánh", 6.512f}, {"Дмитрий Ёж", 5.596f}, {"Ελένη Σταύρου", 6.689f}, {"דניאל כהן (Dan)", 6.448f}, {"佐藤 さくら", 5.212f},
                                    {"김민준", 2.760f}, {"Ada 🎯🔥", 4.334f}})
        CHECK_MSG(width(text, 1) >= real - 0.001f && width(text, 1) < real * 1.2f, "%s: %.3f, really %.3f", text, width(text, 1), real);
    // What stands above a letter needs no room, nor does what sets a name apart.
    CHECK(width("Zoe\u0308", 1) == width("Zoe", 1) && width(plain("محمد"), 1) == width("محمد", 1) && width("👨\u200D👩", 1) == 2 * width("👨", 1));
}

/// Words that a shaper lays out are as wide as he says, as a whole, and without him or when he does not know there is room for the widest letters.
TEST(Text_WhoKnowsHowWideAWordIs) {
    const float guess = width("محمد", 1), blank = width(" ", 1);
    CHECK_IN_RANGE(guess, 3.39f, 3.41f);
    static int asked;
    asked = 0;
    ask_how_wide_words_are([](std::u32string_view word) { return asked++, word.size() == 4 ? 1.5f : -1; });
    CHECK(width("محمد", 2) == 3 && width("محمد Ada محمد", 1) == 3 + 2 * blank + width("Ada", 1) && asked == 3);
    CHECK(width("سلا", 1) < guess && width("سلا", 1) > guess / 2 && asked == 5 && width("Ada 7", 1) > 0 && asked == 5);
    CHECK_EQ(fit("محمد محمد", 3 + blank, 1), std::string("محمد محمد"));
    ask_how_wide_words_are(nullptr);
    CHECK_EQ(width("محمد", 1), guess);
}

/// Cut between two signs, whatever the script, and a name from the right stays set apart, with the dots at its end.
TEST(Text_FitInEveryScript) {
    for (const std::string name : {"Дмитрий Александрович", "Ελένη Σταύρου", "محمد علي الأحمد", "דניאל כהן (Dan)", "佐藤 さくら", "김민준 김민준", "สมชาย ที่น้ำ", "प्रिया शर्मा", "👨\u200D👩\u200D👧👨\u200D👩\u200D👧 🇧🇷🇨🇭", "Zoe\u0308 Zoe\u0308 Zoe\u0308"}) {
        const std::string set_apart = plain(name);
        CHECK_EQ(set_apart.starts_with("\u2068"), name.starts_with("م") || name.starts_with("ד") || name.starts_with("佐"));
        size_t longest = 0;
        for (float room = 0.8f; room < width(name, 1); room += 0.1f)
            for (const bool end : {false, true}) {
                const std::string cut = end ? fit_end(set_apart, room, 1) : fit(set_apart, room, 1);
                std::string bare = cut;
                for (const char* part : {"\u2068", "\u2069", "…"}) {
                    const size_t at = bare.find(part);
                    CHECK_MSG((at != bare.npos) == (part[1] == '\x80' && part[2] == '\xA6' ? true : set_apart != name), "%s: %s", name.c_str(), cut.c_str());
                    if (at != bare.npos) bare.erase(at, 3);
                }
                CHECK_MSG(width(cut, 1) <= room + 0.001f, "%s in %.1f: %s has %.2f", name.c_str(), room, cut.c_str(), width(cut, 1));
                const size_t at = end ? name.size() - bare.size() : 0;
                CHECK_MSG(name.compare(at, bare.size(), bare) == 0, "%s: %s", name.c_str(), bare.c_str());
                const size_t place = end ? at : bare.size();
                std::string_view behind = std::string_view(name).substr(place);
                const coop::u32 next = behind.empty() ? 0 : letters::take(behind);
                CHECK_MSG(!letters::is_mark(next) && next != letters::kTogether && !name.substr(0, place).ends_with("\u200D"), "in the middle of a sign of %s: %s", name.c_str(), bare.c_str());
                longest = std::max(longest, bare.size());
            }
        CHECK(longest > name.size() / 2);
    }
}

/// Whose shapes its signs have does not get lost where a name is cut, at whichever end, and takes no room.
TEST(Text_CutInItsShapes) {
    const std::string name = "田中直樹 直子";
    const std::string whole = letters::alone(name, letters::Shapes::Japan);
    CHECK_EQ(plain(name, letters::Shapes::Japan), whole);
    CHECK_EQ(plain(whole), whole);
    CHECK_EQ(width(whole, 2), width(name, 2));
    CHECK_EQ(plain("直<b>", letters::Shapes::Korea), letters::alone("直‹b>", letters::Shapes::Korea));
    int cuts = 0;
    for (float room = 1.9f; room < width(name, 1); room += 0.3f, cuts++) {
        const std::string first = fit(whole, room, 1), last = fit_end(whole, room, 1);
        for (const std::string& cut : {first, last}) {
            std::string_view rest = cut;
            CHECK_MSG(letters::said_by(letters::take(rest)) == letters::Shapes::Japan && cut.ends_with("\u2069") && cut.find("\u2068") == cut.npos && width(cut, 1) <= room, "%s", cut.c_str());
        }
        CHECK(first.find("田") != first.npos && last.find("子") != last.npos);
    }
    CHECK(cuts > 10);
    // A line that begins in the middle of one has nothing put before it: what it had stands in the line above.
    CHECK_EQ(fit("直子直子\u2069 has joined.", 4, 1), std::string("直子直…"));
}

TEST(Text_Fit) {
    CHECK_EQ(fit("Hanna", 20, 4), std::string("Hanna"));
    const std::string cut = fit("Hanna the Great and Terrible", 30, 4);
    CHECK_EQ(cut, std::string("Hanna the Gre…"));
    CHECK(width(cut, 4) <= 30);
    CHECK_EQ(fit("Hanna the Great", 23.5f, 4), std::string("Hanna the…"));  // no blank before the dots
    CHECK_EQ(fit("abc", 0, 4), std::string("…"));
    for (int room = 0; room < 60; room++) {  // never in the middle of a character
        const std::string s = fit("ŁŁŁŁ你你你你😀😀ЖЖЖЖ", float(room), 4);
        for (size_t i = 0; i < s.size();) {
            const unsigned char c = (unsigned char)s[i];
            const size_t n = c < 0x80 ? 1 : c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : 2;
            CHECK((c & 0xC0) != 0x80 && i + n <= s.size());
            i += n;
        }
    }
}

TEST(Text_TheEndIsWhatStays) {
    CHECK_EQ(fit_end("Hanna", 20, 4), std::string("Hanna"));
    const std::string cut = fit_end("Hanna the Great and Terrible", 30, 4);
    CHECK_EQ(cut, std::string("…at and Terrible"));
    CHECK(width(cut, 4) <= 30);
    CHECK_EQ(fit_end("abc", 0, 4), std::string("…"));
}

TEST(Text_WholeCharacters) {
    CHECK(characters_of("") == 0 && characters_of("Nora") == 4 && characters_of("Łucja Ж") == 7 && characters_of("你😀") == 2);
    std::string text = "aЖ你😀";
    for (const char* left : {"aЖ你", "aЖ", "a", "", ""}) {
        drop_last(text);
        CHECK_EQ(text, std::string(left));
    }
    // What the eye takes for one sign goes at once: an accent that is written behind its letter, two of them, the colour of a skin, a flag.
    for (const auto& [before, after] : {std::pair{"Zoe\xCC\x88", "Zo"}, {"Ne\xCC\x82\xCC\x81", "N"}, {"A👍🏽", "A"}, {"A🇧🇷", "A"}, {"🇨🇭🇧🇷", "🇨🇭"}, {"👨\u200D👩\u200D👧", ""}, {"ที่", ""}, {"हि", ""}, {"A❤\uFE0F", "A"}, {"A🇧", "A"}, {"\xCC\x88", ""}}) {
        text = before;
        drop_last(text);
        CHECK_MSG(text == after, "%s became %s", before, text.c_str());
    }
}

TEST(Text_Wrap) {
    CHECK_EQ(wrap("one line", 60, 4, 3), std::string("one line"));
    CHECK_EQ(wrap("The host has ended the game.", 51, 4.2f, 3), std::string("The host has ended the\ngame."));
    CHECK_EQ(wrap("a  b", 60, 4, 2), std::string("a  b"));
    CHECK_EQ(lines_of(wrap("one two three four five six seven eight nine ten eleven twelve thirteen", 40, 4, 3)), 3);
    CHECK(wrap("one two three four five six seven eight nine ten eleven twelve thirteen", 40, 4, 3).ends_with("…"));
    CHECK_EQ(lines_of(wrap("Donaudampfschifffahrtsgesellschaft", 40, 4, 3)), 1);
    CHECK_EQ(wrap("", 40, 4, 3), std::string());
    CHECK_EQ(lines_of(""), 0);
}

TEST(Toasts_OneAfterTheOther) {
    Toasts t;
    CHECK(!t.next(0));
    t.push("Co-op", "Ayse has joined.", 1);
    t.push("Co-op", "Ayse has joined.", 1.1);  // twice is once
    t.push("Co-op", "Bob has joined.", 2);
    CHECK_EQ(t.waiting(), size_t(2));
    CHECK_EQ(t.next(3)->text, std::string("Ayse has joined."));
    CHECK_EQ(t.next(5)->text, std::string("Bob has joined."));
    CHECK(!t.next(7));
}

/// The host turns a switch off, on and off again while a guest sees nothing: what that one reads last is how it is.
TEST(Toasts_TheLastWordIsReadLast) {
    Toasts t;
    for (int i = 0; i < 3; i++) t.push("Co-op", i % 2 ? "Friendly fire is on." : "Friendly fire is off.", i);
    CHECK_EQ(t.next(5)->text, std::string("Friendly fire is on."));
    CHECK_EQ(t.next(7)->text, std::string("Friendly fire is off."));
    CHECK(!t.next(9));
}

TEST(Toasts_OldNewsIsDropped) {
    Toasts t;
    for (int i = 0; i < 10; i++) t.push("Co-op", "message " + std::to_string(i), i);
    CHECK_EQ(t.waiting(), size_t(6));
    CHECK_EQ(t.next(10)->text, std::string("message 4"));
    CHECK_EQ(t.next(66.5)->text, std::string("message 7"));  // a scene has loaded for a minute
    CHECK(!t.next(100) && t.waiting() == 0);
}

/// Lines with several names, by chance: cut at either end, broken into lines, set apart once more, put into a message. Each sign keeps what is said about it.
TEST(Text_AnyLineKeepsWhatIsSaid) {
    using letters::Shapes;
    using Seen = std::vector<std::pair<coop::u32, Shapes>>;
    // The Chinese signs of a text, each with what is said about the name in which it stands: the rule by which game/letters reads it, written once more.
    const auto signs_in = [](std::string_view text) {
        Seen all;
        std::vector<Shapes> open{Shapes::Unsaid};
        while (!text.empty()) {
            const coop::u32 c = letters::take(text);
            if (letters::is_begin(c)) open.push_back(letters::said_by(c));
            else if (c == letters::kEnd && open.size() > 1) open.pop_back();
            else if (letters::is_of_china(c)) all.push_back({c, open.back()});
        }
        return all;
    };
    const auto begins = [](const Seen& all, const Seen& part) { return part.size() <= all.size() && std::equal(part.begin(), part.end(), all.begin()); };
    const auto ends = [](const Seen& all, const Seen& part) { return part.size() <= all.size() && std::equal(part.rbegin(), part.rend(), all.rbegin()); };
    static constexpr const char* kBits[] = {"割", "直", "海", "の", "a", " ", "7", "م", "ن", "민", "骨", "<", "𠮷", "e\u0301", "(", "🎯", "、"};
    coop::net::Random r(7);
    int cuts = 0;
    for (int round = 0; round < 3000; round++) {
        std::string line;
        for (int i = 1 + r.below(4); i > 0; i--) {
            if (r.chance(0.7)) line += r.chance(0.5) ? "The game of " : ", ";
            std::string name;
            for (int n = 1 + r.below(10); n > 0; n--) name += kBits[r.below(int(std::size(kBits)))];
            line += plain(coop::net::clean_name(name, "割"), Shapes(r.below(6)));
            if (r.chance(0.6)) line += r.chance(0.5) ? " is away" : " 1";
        }
        const std::string whole = r.chance(0.5) ? plain(line) : line;
        const Seen all = signs_in(whole);
        const float room = 2 + 30 * float(r.unit());
        CHECK_MSG(all == signs_in(line), "%s", line.c_str());
        CHECK_MSG(begins(all, signs_in(fit(whole, room, 1))) && ends(all, signs_in(fit_end(whole, room, 1))), "%.1f: %s", room, line.c_str());
        CHECK_MSG(begins(all, signs_in(wrap(whole, room, 1, 3))) && begins(all, signs_in(wrap(plain("Your run with " + fit(whole, room, 1)), room, 1, 3))), "%.1f: %s", room, line.c_str());
        Toasts toasts;
        toasts.push("x", line, 0);
        CHECK_MSG(begins(all, signs_in(toasts.next(0)->text)), "%s", line.c_str());
        cuts += signs_in(fit(whole, room, 1)).size() < all.size();
        if (testing::failures() > 10) return;
    }
    CHECK(cuts > 300);
}

TEST(Toasts_OneThatGoesWithItsSceneComesAgain) {
    Toasts t;
    t.push("Co-op", "The host has ended the game.", 10);
    t.push("Co-op", "Bob has joined.", 10);
    CHECK_EQ(t.next(10)->text, std::string("The host has ended the game."));
    t.scene_goes(10.5);  // he is fetched home at once
    CHECK_EQ(t.next(15)->text, std::string("The host has ended the game."));
    CHECK_EQ(t.next(17.5)->text, std::string("Bob has joined."));
    t.scene_goes(20);  // that one has been read
    CHECK(!t.next(21));
    t.scene_goes(22);
    CHECK(!t.next(23));
}

// What costs him something: he has to have read it, and time to do something about it. It comes before all others, and stays until then.
TEST(Toasts_OneThatHeHasToRead) {
    Toasts t;
    constexpr double kFrame = 0.1;
    double now = 100, free_at = 0;
    std::vector<std::string> up;
    std::vector<double> at;
    bool black = false;
    /// Frames until he has read it, or for this long.
    const auto asks = [&](double seconds, bool panel_open = false) {
        for (const double end = now + seconds; now < end; now += kFrame) {
            if (t.has_read("Title", "costs", panel_open, now)) return true;
            if (black || now < free_at) continue;
            if (const auto toast = t.next(now)) up.push_back(toast->text), at.push_back(now), free_at = now + 2;
        }
        return false;
    };
    t.push("Co-op", "first", now), t.push("Co-op", "second", now);
    up.push_back(t.next(now)->text), free_at = now + 2;  // one is up already
    black = true;
    CHECK(!asks(10) && t.waiting() == 2);
    black = false;
    CHECK(asks(20));
    CHECK_EQ(up, std::vector<std::string>({"first", "costs", "costs", "costs"}));
    CHECK_EQ(int(std::lround(now - at[0])), int(Toasts::kRead));
    CHECK_EQ(t.next(now)->text, std::string("second"));
    // He has opened the panel meanwhile, and looks for the button. The others go on.
    t.push("Co-op", "third", now);
    up.clear(), at.clear(), free_at = now;
    CHECK(!asks(1) && !asks(14, true));
    CHECK_EQ(up, std::vector<std::string>({"costs", "costs", "costs", "third"}));
    CHECK(asks(0.5));
    // He has just joined by the panel, and it is still open. When he closes it and opens it again he looks for the button.
    free_at = now;
    CHECK(!asks(5.5, true) && asks(1, true));
    free_at = now;
    CHECK(!asks(3, true) && !asks(1) && !asks(10, true) && asks(0.5));
    // Nobody asks any more: it is not said, and later it begins anew.
    up.clear(), free_at = now;
    black = true;
    CHECK(!asks(1));
    now += 5;
    CHECK(!t.next(now) && t.waiting() == 0);
    black = false;
    CHECK(!asks(3));
    now += 5;
    up.clear(), free_at = now;
    CHECK(!asks(5.5) && asks(1) && up.size() == 3);
    // The scene goes with the message.
    CHECK(!asks(5));
    t.scene_goes(now);
    free_at = now;
    CHECK(!asks(5) && asks(1.5));
}

// What only has to be known: before all others too, but once, and nobody waits for his panel.
TEST(Toasts_OneThatHeOnlyHasToKnow) {
    Toasts t;
    double now = 100;
    t.push("Co-op", "first", now);
    CHECK(!t.has_read("Title", "brings nothing", false, now, true));
    CHECK_EQ(t.next(now)->text, std::string("brings nothing"));
    for (; now < 101.9; now += 0.1) CHECK(!t.has_read("Title", "brings nothing", now > 101, now, true));
    now = 102.05;
    CHECK(t.has_read("Title", "brings nothing", true, now, true));
    CHECK(t.next(now)->text == "first" && !t.next(now + 3));
}

/// The letters of a message are drawn before it is shown, so whoever draws them asks which one it will be: that is always the one that comes then.
TEST(Toasts_WhichOneComes) {
    Toasts t;
    const auto the_same = [&](double now) {
        const std::string before = t.first(now).text;
        const auto toast = t.next(now);
        return toast && toast->text == before ? before : "first() says '" + before + "', and next() " + (toast ? "'" + toast->text + "'" : "nothing");
    };
    // Nothing else is waiting.
    CHECK(!t.has_read("Title", "costs", false, 100));
    CHECK_EQ(int(t.waiting()), 1);
    CHECK_EQ(the_same(100), std::string("costs"));
    // It comes before the others, as long as he needs it and somebody asks for it.
    t.push("Co-op", "first", 101), t.push("Co-op", "second", 101);
    for (double now = 100.5; now < 106; now += 0.5) CHECK(!t.has_read("Title", "costs", false, now));
    CHECK_EQ(the_same(105.5), std::string("costs"));
    CHECK_EQ(the_same(106.2), std::string("first"));   // he has had his time, and nobody has asked since
    CHECK_EQ(the_same(108), std::string("second"));
    CHECK_EQ(int(t.waiting()), 0);
}
TEST(Toasts_TextsAreCutAndHarmless) {
    Toasts t;
    t.push("A title that is much longer than titles are", "<size=900>" + std::string(200, 'x'), 0);
    const auto toast = t.next(0);
    REQUIRE(toast.has_value());
    CHECK(width(toast->title, 1) <= 14 && width(toast->text, 1) <= 40);
    CHECK(toast->text.starts_with("‹size=900>xxx") && toast->text.ends_with("…"));
}
