// Font files with nothing in them but a list of their letters, in the two forms in which such a list stands in real ones.
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "game/letters/font_files.hpp"
#include "testing.hpp"

using namespace coop;
using namespace coop::letters;
namespace fs = std::filesystem;

namespace {

using Letters = std::vector<std::pair<u32, u32>>;  // from, to

struct Piece : std::string {
    Piece& half(u32 v) { return *this += char(v >> 8), *this += char(v), *this; }
    Piece& word(u32 v) { return half(v >> 16), half(v); }
};

/// Format 4: segments, in every second one with a table of its own.
Piece segments(const Letters& letters) {
    Piece ends, begins, steps, places, pictures;
    const u32 n = u32(letters.size()) + 1;
    u32 next = 1;
    for (size_t i = 0; i < letters.size(); i++) {
        const auto [from, to] = letters[i];
        ends.half(to), begins.half(from);
        if (i % 2) {
            steps.half(0);
            places.half((n - u32(i)) * 2 + u32(pictures.size()));
            for (u32 c = from; c <= to; c++) pictures.half(c == from + 1 ? 0 : next++);  // the second one of these has no picture
        } else {
            steps.half(next - from), places.half(0);
            next += to - from + 1;
        }
    }
    ends.half(0xFFFF), begins.half(0xFFFF), steps.half(1), places.half(0);
    Piece t;
    t.half(4).half(16 + n * 8 + u32(pictures.size())).half(0).half(n * 2).half(0).half(0).half(0);
    t += ends, t.half(0), t += begins, t += steps, t += places, t += pictures;
    return t;
}
/// Format 12: groups.
Piece groups(const Letters& letters) {
    Piece t;
    t.half(12).half(0).word(16 + 12 * u32(letters.size())).word(0).word(u32(letters.size()));
    u32 next = 1;
    for (const auto& [from, to] : letters) t.word(from).word(to).word(next), next += to - from + 1;
    return t;
}

/// A font from `at` on in its file. `pictures`: in colour, so many points high.
Piece font(const Letters& letters, bool long_list, std::vector<std::string> tables = {"glyf"}, u32 at = 0, u32 pictures = 0) {
    const Piece list = long_list ? groups(letters) : segments(letters);
    if (pictures) tables = {"CBDT", "CBLC"};
    Piece t;
    t.word(0x00010000).half(u32(tables.size()) + 1).half(0).half(0).half(0);
    const u32 behind = at + 12 + 16 * (u32(tables.size()) + 1);
    t += "cmap", t.word(0).word(behind).word(20 + u32(list.size()));
    for (const std::string& name : tables) t += name, t.word(0).word(name == "CBLC" ? behind + 20 + u32(list.size()) : behind).word(0);
    t.half(0).half(2).half(1).half(0).word(20);              // for an old computer: not looked at
    t.half(3).half(long_list ? 10 : 1).word(20);
    t += list;
    if (pictures) t.word(0x00030000).word(1), t += std::string(44, '\0'), t.half(pictures << 8 | pictures).word(0);
    return t;
}

struct Folder {
    fs::path path;
    explicit Folder(const char* name) : path(fs::temp_directory_path() / "coop-tests" / (std::string("letters-") + name)) {
        fs::remove_all(path);
        fs::create_directories(path);
    }
    ~Folder() {
        std::error_code none;
        fs::remove_all(path, none);
    }
    void put(const std::string& name, const std::string& bytes) { std::ofstream(path / name, std::ios::binary) << bytes; }
    std::string where() const { return path.generic_string(); }
};

std::string name_of(const std::optional<FontFile>& f) { return f ? f->path.substr(f->path.rfind('/') + 1) + (f->face ? "#" + std::to_string(f->face) : "") + (f->pictures ? " in colour, " + std::to_string(f->pictures) : "") : "none"; }

/// One letter.
std::string with(FontFiles& files, u32 letter) {
    const char32_t one[] = {char32_t(letter)};
    return name_of(files.with({one, 1}));
}

const Letters kThai{{0xE01, 0xE3A}, {0xE3F, 0xE5B}}, kLatin{{0x20, 0x7E}, {0xA0, 0x17F}}, kHan{{0x3041, 0x30FF}, {0x4E00, 0x9FFF}, {0xAC00, 0xD7A3}, {0x20000, 0x2A6DF}};

}  // namespace

TEST(Fonts_BothKindsOfLists) {
    Folder folder("lists");
    folder.put("Short.ttf", font(kThai, false));
    folder.put("Long.ttf", font({{0x1200, 0x137C}, {0x10800, 0x10805}}, true));
    FontFiles files(folder.where());
    for (const auto& [letter, wanted] : {std::pair{0xE00u, "none"}, {0xE01u, "Short.ttf"}, {0xE3Au, "Short.ttf"}, {0xE3Bu, "none"}, {0xE3Fu, "Short.ttf"}, {0xE40u, "none"}, {0xE41u, "Short.ttf"}, {0xE5Bu, "Short.ttf"}, {0xE5Cu, "none"},
                                         {0x11FFu, "none"}, {0x1200u, "Long.ttf"}, {0x137Cu, "Long.ttf"}, {0x137Du, "none"}, {0x10800u, "Long.ttf"}, {0x10805u, "Long.ttf"}, {0x10806u, "none"}, {0x10E01u, "none"}, {0xFFFFu, "none"}})
        CHECK_MSG(with(files, letter) == wanted, "U+%04X: %s", letter, with(files, letter).c_str());
    CHECK_EQ(files.size(), size_t(2));
}

/// Of several the plain one, whatever the folder lists first; and the one that is made for the script before one that has it as well.
TEST(Fonts_ThePlainOneFirst) {
    Folder folder("plain");
    for (const char* name : {"NotoSansThai-Bold.ttf", "NotoSansThai-Regular.ttf", "NotoSerifThai-Regular.ttf", "NotoSansThaiUI-Regular.ttf"}) folder.put(name, font(kThai, false));
    folder.put("AAA-Regular.ttf", font({{0x20, 0xFFF0}}, true));
    folder.put("NotoNaskhArabic-Regular.ttf", font({{0x600, 0x6FF}}, false));
    FontFiles files(folder.where());
    CHECK_EQ(with(files, 0xE01), std::string("NotoSansThai-Regular.ttf"));
    CHECK_EQ(with(files, 0x627), std::string("NotoNaskhArabic-Regular.ttf"));
    CHECK_EQ(with(files, 0x905), std::string("AAA-Regular.ttf"));
}

/// Android has the letters of Japan, Korea and China in one file with several fonts, and a Chinese one looks different in each.
TEST(Fonts_WhichOfSeveralInOneFile) {
    Folder folder("several");
    Piece file;
    file += "ttcf", file.word(0x00010000).word(4);
    for (int i = 0; i < 4; i++) file.word(28);
    file += font(kHan, true, {"CFF "}, 28);
    folder.put("NotoSansCJK-Regular.ttc", file);
    FontFiles files(folder.where());
    for (const auto& [text, wanted] : {std::pair{"佐藤 さくら", ""}, {"김", "#1"}, {"金민", "#1"}, {"王小", "#2"}, {"𠀁", "#2"}, {"ㄅ王", "#3"}, {"Ada", "#2"}})
        CHECK_MSG(name_of(files.with(U"王", which_of_china(text))) == std::string("NotoSansCJK-Regular.ttc") + wanted, "%s: %s", text, name_of(files.with(U"王", which_of_china(text))).c_str());
}

/// What is said about a name decides, whatever stands in it. The file of a Quest 3 has ten fonts, five of each kind; an older one had none for Hong Kong.
TEST(Fonts_WhoseShapesAreSaid) {
    for (const u32 fonts : {4u, 5u, 8u, 10u}) {
        Folder folder("said");
        Piece file;
        file += "ttcf", file.word(0x00010000).word(fonts);
        for (u32 i = 0; i < fonts; i++) file.word(12 + 4 * fonts);
        file += font(kHan, true, {"CFF "}, 12 + 4 * fonts);
        folder.put("NotoSansCJK-Regular.ttc", file);
        FontFiles files(folder.where());
        for (const char* text : {"王", "王さ", "王민", "ㄅ王", "Ada"})
            for (const auto& [said, wanted] : {std::pair{Shapes::Japan, 0}, {Shapes::Korea, 1}, {Shapes::China, 2}, {Shapes::Taiwan, 3}, {Shapes::HongKong, fonts % 5 ? 3 : 4}}) {
                const auto found = files.with(U"王", which_of_china(text, said));
                CHECK_MSG(found && found->face == wanted, "%u fonts, %s in the shapes of %s: %d", fonts, text, std::string(word_for(said)).c_str(), found ? found->face : -1);
            }
        CHECK_EQ(files.with(U"王", which_of_china("王さ", Shapes::Unsaid))->face, 0);
    }
}

/// Where every country has a file of its own, each name gets the one of its country. So it is on a PC that runs the game: Venture gives the name of the headset's one file to the Chinese font of
/// Windows, which has two kinds of the same, and puts the others beside it. So it was on older Androids too.
TEST(Fonts_AFileForEachCountry) {
    const auto two = [](const Letters& letters) {
        Piece file;
        file += "ttcf", file.word(0x00010000).word(2).word(20).word(20);
        file += font(letters, true, {"glyf"}, 20);
        return file;
    };
    Folder folder("countries");
    folder.put("NotoSansCJK-Regular.ttc", two({{0x3041, 0x30FF}, {0x4E00, 0x9FFF}}));
    folder.put("NotoSansJP-Regular.otf", two({{0x3041, 0x30FF}, {0x4E00, 0x8FFF}}));  // not all signs of the others
    folder.put("NotoSansKR-Regular.otf", font({{0x4E00, 0x9FFF}, {0xAC00, 0xD7A3}}, false));
    folder.put("NotoSansTC-Regular.otf", two({{0x3105, 0x312F}, {0x4E00, 0x9FFF}}));
    folder.put("NotoSansSymbols-Regular-Subsetted.ttf", font({{0x2600, 0x26FF}}, false));
    folder.put("Roboto-Regular.ttf", font(kLatin, false));
    const auto of = [&](const char* text, Shapes said, const char32_t* sign) {
        FontFiles files(folder.where());
        return name_of(files.with(sign, which_of_china(text, said)));
    };
    for (const auto& [said, wanted] : {std::pair{Shapes::Japan, "NotoSansJP-Regular.otf"}, {Shapes::Korea, "NotoSansKR-Regular.otf"}, {Shapes::China, "NotoSansCJK-Regular.ttc"},
                                       {Shapes::Taiwan, "NotoSansTC-Regular.otf"}, {Shapes::HongKong, "NotoSansTC-Regular.otf"}, {Shapes::Unsaid, "NotoSansCJK-Regular.ttc"}})
        CHECK_MSG(of("田", said, U"田") == wanted, "%s: %s", std::string(word_for(said)).c_str(), of("田", said, U"田").c_str());
    // When nobody has said it, what else stands in the name says it here as well, and each of these letters comes out of the file that is made for it.
    CHECK_EQ(of("田さ", Shapes::Unsaid, U"田"), std::string("NotoSansJP-Regular.otf"));
    CHECK_EQ(of("さ", Shapes::Unsaid, U"さ"), std::string("NotoSansJP-Regular.otf"));
    CHECK_EQ(of("민", Shapes::Unsaid, U"민"), std::string("NotoSansKR-Regular.otf"));
    CHECK_EQ(of("ㄅ", Shapes::Unsaid, U"ㄅ"), std::string("NotoSansTC-Regular.otf"));
    CHECK_EQ(of("鿿", Shapes::Japan, U"鿿"), std::string("NotoSansCJK-Regular.ttc"));  // better another shape than a box
    folder.put("NotoSansHK-Regular.otf", font({{0x4E00, 0x9FFF}}, false));
    CHECK_EQ(of("田", Shapes::HongKong, U"田"), std::string("NotoSansHK-Regular.otf"));
    fs::remove(folder.path / "NotoSansCJK-Regular.ttc");
    folder.put("NotoSansSC-Regular.otf", font({{0x4E00, 0x9FFF}}, false));
    CHECK_EQ(of("田", Shapes::China, U"田"), std::string("NotoSansSC-Regular.otf"));
    CHECK_EQ(of("田", Shapes::Japan, U"田"), std::string("NotoSansJP-Regular.otf"));
}

/// Nobody has said whose they are: then every kind of kana, hangul and bopomofo says it, not only the usual ones.
TEST(Fonts_WhatElseStandsInTheName) {
    for (const auto& [name, wanted] : {std::pair{"タロウ直", 0}, {"ﾀﾛｳ直", 0}, {"直ㇰ", 0}, {"민直", 1}, {"ㅋㅋ直", 1}, {"ﾡ直", 1}, {"ㄅ直", 3}, {"ㆠ直", 3}, {"直", 2}, {"直，", 2}, {"直！Ａ", 2}, {"直\uFF65", 2}})
        CHECK_MSG(which_of_china(name) == wanted, "%s: %d and not %d", name, which_of_china(name), wanted);
}

/// A word comes out of one font: marks stand right only on letters of their own.
TEST(Fonts_AllLettersOfAWord) {
    Folder folder("word");
    folder.put("NotoSansThai-Regular.ttf", font({{0xE01, 0xE30}}, false));
    folder.put("NotoSansThaiUI-Regular.ttf", font({{0xE01, 0xE48}}, false));
    FontFiles files(folder.where());
    CHECK_EQ(name_of(files.with(U"กข")), std::string("NotoSansThai-Regular.ttf"));
    CHECK_EQ(name_of(files.with(U"ก่")), std::string("NotoSansThaiUI-Regular.ttf"));
    CHECK_EQ(name_of(files.with(U"กa")), std::string("none"));
}

/// Pictures in colour: those that the engine can draw. A font of coloured outlines would be seen as nothing.
TEST(Fonts_PicturesThatCanBeDrawn) {
    Folder folder("pictures");
    folder.put("NotoColorEmojiFlags.ttf", font({{0x1F3AF, 0x1F3AF}}, true, {"glyf", "COLR"}));
    folder.put("Symbols.ttf", font({{0x1F3AF, 0x1F3AF}}, true));
    {
        FontFiles files(folder.where());
        CHECK_EQ(with(files, 0x1F3AF), std::string("Symbols.ttf"));
    }
    folder.put("NotoColorEmoji.ttf", font({{0x1F3AF, 0x1F600}}, true, {}, 0, 55));
    folder.put("NotoColorEmojiLegacy.ttf", font({{0x1F3AF, 0x1F3AF}}, true, {}, 0, 109));  // a Quest 3 has both: the finer ones, and what only the other one has
    FontFiles files(folder.where());
    CHECK_EQ(with(files, 0x1F3AF), std::string("NotoColorEmojiLegacy.ttf in colour, 109"));
    CHECK_EQ(with(files, 0x1F600), std::string("NotoColorEmoji.ttf in colour, 55"));
}

/// Somebody has a name in letters that nobody has. That opens no files, and whoever comes after him finds his own.
TEST(Fonts_ManyLettersInVain) {
    Folder folder("vain");
    for (int i = 0; i < 40; i++) folder.put("Some" + std::to_string(i) + "-Regular.ttf", font(kLatin, i % 2 == 0));
    folder.put("NotoSansThai-Regular.ttf", font(kThai, false));
    folder.put("NotoSansSymbols-Regular.ttf", font({{0x12380, 0x12390}}, true));
    FontFiles files(folder.where());
    for (u32 c = 0x12000; c < 0x12040; c++) CHECK(with(files, c) == "none");
    CHECK_EQ(files.opened(), 0);
    CHECK(with(files, 0x12391) == "none" && files.opened() == 1);  // its neighbours are there
    CHECK_EQ(with(files, 0xE01), std::string("NotoSansThai-Regular.ttf"));
    CHECK_EQ(files.opened(), 2);
}

/// Files that are cut off, empty or no fonts at all are passed over, and so is a folder that is not there.
TEST(Fonts_BrokenFiles) {
    Folder folder("broken");
    const std::string good = font(kThai, false);
    for (size_t n = 0; n < good.size(); n += 7) folder.put("Cut" + std::to_string(n) + ".ttf", good.substr(0, n));
    std::string noise = good;
    for (size_t i = 0; i < noise.size(); i++) noise[i] = char(noise[i] ^ (i * 37));
    folder.put("Noise.ttf", noise);
    folder.put("Lying.ttc", std::string("ttcf\0\1\0\0\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF", 16));
    folder.put("fonts.xml", "<familyset/>");
    folder.put("Whole.ttf", good);
    fs::create_directories(folder.path / "folder.ttf");
    FontFiles files(folder.where());
    for (const u32 letter : {0xE01u, 0xE5Bu, 0x41u, 0x1F600u}) {
        const std::string found = with(files, letter);
        CHECK_MSG(letter == 0xE01 || letter == 0xE5B ? found == "Whole.ttf" || found.starts_with("Cut") : found == "none" || found == "Noise.ttf", "U+%04X: %s", letter, found.c_str());
    }
    FontFiles nowhere(folder.where() + "/nowhere");
    CHECK(with(nowhere, 0xE01) == "none" && nowhere.size() == 0);
}
