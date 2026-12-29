// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Unity.TextMeshPro/FontStyles.hpp"
#include "gen/Unity.TextMeshPro/FontWeight.hpp"
#include "gen/Unity.TextMeshPro/OTL_FeatureTag.hpp"
#include "gen/Unity.TextMeshPro/TMP_Character.hpp"
#include "gen/Unity.TextMeshPro/TMP_FontAsset.hpp"
#include "gen/Unity.TextMeshPro/TMP_FontAssetUtilities.hpp"
#include "gen/Unity.TextMeshPro/TMP_Settings.hpp"
#include "gen/Unity.TextMeshPro/TMP_Text.hpp"
#include "gen/UnityEngine.CoreModule/HideFlags.hpp"
#include "gen/UnityEngine.CoreModule/Resources.hpp"
#include "gen/UnityEngine.TextCoreFontEngineModule/Glyph.hpp"
#include "gen/UnityEngine.TextCoreFontEngineModule/GlyphMetrics.hpp"
#include "gen/UnityEngine.TextCoreFontEngineModule/GlyphRect.hpp"
#include "gen/UnityEngine.TextCoreFontEngineModule/GlyphRenderMode.hpp"
#include "gen/UnityEngine.TextRenderingModule/Font.hpp"
#include "il2/il2.hpp"

#include "game/letters/letters.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <set>
#include <utility>
#include <vector>

#include "base/letters.hpp"
#include "base/log.hpp"
#include "base/mutation.hpp"
#include "game/letters/font_files.hpp"
#include "game/letters/glue/shaper.hpp"
#include "game/panel/text.hpp"

namespace coop::letters {

namespace g = ::game;

namespace {

/// How finely the letters are drawn into the pictures from which the texts take them, and how much room is around each.
constexpr int kDrawn = 64, kAround = 6, kPicture = 1024;
/// Pictures in colour have the size that they have in their file.
constexpr int kColourAround = 1, kColourPicture = 512;
/// So many new letters are drawn in one frame when there is time: ten million instructions or so.
constexpr int kAtATime = 3;

/// The game's texts put one letter behind the other. So each sign of a word that has been shaped gets a number of its own for them, with the place that it has
/// there. The numbers are those of ten planes of Unicode in which there is nothing. When the texts make capitals, look for a blank or end a line, they see only
/// the lower half of a number: 61 would become a capital A, and at AD they would look for a hyphen for ever. So the lower half is always one that Unicode gives
/// to no letter and no sign.
constexpr u32 kFirstPlane = 0x4, kLastPlane = 0xD, kFirstOfPlane = 0xE000, kInPlane = 0x1900;
constexpr u32 kSigns = (kLastPlane - kFirstPlane + 1) * kInPlane;
constexpr bool is_sign(u32 c) { return c >> 16 >= kFirstPlane && c >> 16 <= kLastPlane; }
constexpr u32 number_of_sign(u32 n) { return (kFirstPlane + n / kInPlane) << 16 | (kFirstOfPlane + n % kInPlane); }
static_assert(number_of_sign(0) == 0x4E000 && number_of_sign(kInPlane - 1) == 0x4F8FF && number_of_sign(kInPlane) == 0x5E000 && number_of_sign(kSigns - 1) == 0xDF8FF);
/// What the texts show for a letter that nobody has.
constexpr u32 kBox = 0x25A1;
/// So finely are the places told apart, in parts of a point: a sign that stands nearly as another one does needs no number of its own.
constexpr float kFine = 16;
/// Names come and go. So many words are remembered.
constexpr size_t kWords = 1000;

/// Fonts that lie in the game's own files, for its letters of other languages, and are used by none of the texts in which names stand.
enum Own { kArial, kPixels, kIcons = kPixels + 4, kOwn };
/// Those of points are one for each country, in the order of which_of_china. Hong Kong has none; that of Taiwan is nearest.
constexpr int pixels_of(int of_china) { return kPixels + std::min(of_china, 3); }
struct Lying {
    const char* path;
    const char* what;
    int drawn;
};
constexpr Lying kLying[kOwn] = {
    {"ARIAL", "Arabic", kDrawn},
    {"fonts & materials/pixel/fusion-pixel-10px-monospaced-ja", "Japanese, in points", 60},  // six for each of its ten
    {"fonts & materials/pixel/fusion-pixel-10px-monospaced-ko", "Korean, in points", 60},
    {"fonts & materials/pixel/fusion-pixel-10px-monospaced-zh_hans", "Chinese, Japanese and Korean, in points", 60},
    {"fonts & materials/pixel/fusion-pixel-10px-monospaced-zh_hant", "the long signs of China, in points", 60},
    {"fonts & materials/vendos/fontawesome/fa6", "pictures of one colour", kDrawn},
};

using Text = std::u32string;
using View = std::u32string_view;

bool is_skin(u32 c) { return c >= 0x1F3FB && c <= 0x1F3FF; }
/// No font has to have it: it says what is to be done with its neighbours, or which part of a country a black flag is for.
bool needs_no_sign(u32 c) { return is_joiner(c) || c == 0x34F || (c >= 0xFE00 && c <= 0xFE0F) || (c >= 0xE0020 && c <= 0xE007F); }
bool is_hebrew(u32 c) { return (c >= 0x590 && c <= 0x5FF) || (c >= 0xFB1D && c <= 0xFB4F); }
/// The font of the menus has them (IBM Plex Sans Condensed: Latin with all its marks), or nobody sees them, or they are from here.
bool is_always_there(u32 c) { return c < 0x180 || c == 0x2022 || c == 0x2026 || c == 0x2039 || (c >= 0xFE00 && c <= 0xFE0F) || is_sign(c); }

class Fonts {
public:
    static constexpr int kAll = -1;

    Fonts() { lying_.fill(kNotAsked); }

    /// What the game's texts are to get for these words. `most`: so many new letters at once. False: there are more, and what is in `seen` is not to be used.
    /// `in_capitals`: the text will write in them.
    bool see(std::string_view words, int most, std::string& seen, bool in_capitals = false) {
        left_ = most;
        all_ = true;
        seen.clear();
        const std::string placed = as_seen(with_signs_of_china(words), [&](View word, Text& out) {
            if (!in_capitals || std::none_of(word.begin(), word.end(), [](u32 c) { return capital(c) != c; })) return see_word(word, out);
            Text large;
            std::transform(word.begin(), word.end(), std::back_inserter(large), capital);
            return see_word(large, out);
        });
        for (std::string_view rest = placed; !rest.empty() && all_;) {
            const u32 c = take(rest);
            put(seen, is_of_a_country(c) ? c : see_letter(c, kAlike));  // those have been seen to
        }
        ask_the_fonts();
        return all_;
    }

    /// How wide a word is that has to be shaped, in parts of the font size. Negative: nobody can shape it, and it is as wide as its letters.
    float width_of(View word) {
        const Word& w = know(word);
        ask_the_fonts();
        return w.font < 0 ? -1 : w.shaped.width / made_[size_t(w.font)].size;
    }

private:
    struct Made {
        FontFile file;
        il2::Handle<g::TMP_FontAsset> font;  // null: it cannot be opened
        float size = 0;                      // in which its letters are drawn
        void* for_shaping = nullptr;
        std::map<u32, bool> has;             // which letters
        std::set<u32> drawn;
        /// The numbers of its signs in their places: which sign, how far to the right and up, and how far on the next one is.
        std::map<std::array<i32, 4>, u32> numbers;
    };
    struct Word {
        int font = -1;  // none: `seen` as it is, or its letters when that is empty
        Shaped shaped;
        size_t next = 0;  // of its signs: those before it are drawn and stand in `seen`
        float at = 0;     // where that one is
        Text seen;
    };
    FontFiles files_{"/system/fonts"};
    std::vector<Made> made_;
    std::array<int, kOwn> lying_;  // where they are in made_
    std::map<Text, Word, std::less<>> words_;
    std::map<u64, u32> letters_;
    std::vector<u32> missing_;
    u32 signs_ = 0;  // so many have a number
    int left_ = 0;
    bool all_ = true, news_ = false;

    static constexpr int kNotAsked = -2;
    static constexpr int kAlike = -1;  // in the place of a country: all of them draw this letter in the same way

    /// One more of what takes time. False: not in this frame.
    bool may_go_on() {
        if (left_ == 0) return all_ = false;
        left_--;
        return true;
    }

    /// The game asks its fonts how new letters stand beside each other and where marks belong, but a frame later, and then whichever font is open in the engine:
    /// after a name in letters of another one that is the wrong one, and what it does not know stays wrong until the game is closed. So each is asked at once.
    void ask_the_fonts() {
        if (!std::exchange(news_, false) || COOP_MUT("whichever_font_is_open")) return;
        try {
            for (g::TMP_FontAsset* font : *g::TMP_FontAsset::k_FontAssets_FontFeaturesUpdateQueue()) {
                if (!il2::alive(font)) continue;
                font->LoadFontFace();
                font->UpdateGPOSFontFeaturesForNewlyAddedGlyphs();
            }
            g::TMP_FontAsset::UpdateFontAssetsInUpdateQueue();
        } catch (const il2::Error& e) {
            COOP_ERROR("letters: %s", e.what());
        }
    }

    /// To look at all files of the system is enough for one frame.
    void rest_if_they_were_opened() {
        if (files_.looked() && left_ > 0) left_ = 0;
    }

    // ---- words that are shaped

    bool see_word(View word, Text& out) {
        if (COOP_MUT("nothing_is_shaped")) return false;
        if (!words_.contains(word) && !may_go_on()) return true;
        const bool new_files = !files_.looked();
        Word& w = know(word);
        if (new_files) rest_if_they_were_opened();
        for (; w.font >= 0 && w.next < w.shaped.signs.size(); w.next++) {
            Made& m = made_[size_t(w.font)];
            if (!m.drawn.contains(w.shaped.signs[w.next].number) && !may_go_on()) return true;
            put_in_place(m, w);
        }
        out = w.seen;
        return w.font >= 0 || !w.seen.empty();
    }

    Word& know(View word) {
        if (const auto known = words_.find(word); known != words_.end()) return known->second;
        if (words_.size() >= kWords) words_.clear();
        news_ = true;
        Word& w = words_[Text(word)];  // before anything can go wrong: then it is not tried again
        try {
            lay_out(word, w);
        } catch (const il2::Error& e) {
            COOP_ERROR("letters: %s", e.what());
        }
        return w;
    }

    void lay_out(View word, Word& w) {
        Text letters;
        std::copy_if(word.begin(), word.end(), std::back_inserter(letters), [](u32 c) { return !needs_no_sign(c); });
        if (letters.empty()) return;
        // Hebrew without its points is right one behind the other, and stays as the game has it.
        if (is_hebrew(letters[0]) && std::none_of(letters.begin(), letters.end(), is_mark)) return;
        const bool picture = !is_from_the_right(letters[0]) && (is_wide(letters[0]) || is_picture(letters[0]) || letters[0] < 0x80 || letters[0] >= 0x1F000);
        if (const int font = font_for(letters, picture); font >= 0) {
            Made& m = made_[size_t(font)];
            if (!m.for_shaping) m.for_shaping = open_for_shaping(m.font.live(), m.file);
            if (std::optional<Shaped> shaped = shape(m.for_shaping, m.size, word)) {
                w.font = font;
                w.shaped = std::move(*shaped);
                return;
            }
        }
        // Without a font in colour nobody sees the colour of a skin, nor the frame of a key.
        if (picture) std::copy_if(letters.begin(), letters.end(), std::back_inserter(w.seen), [](u32 c) { return !is_skin(c) && c != 0x20E3; });
    }

    /// One font for the whole word: marks stand right only on letters of their own font.
    int font_for(View letters, bool picture) {
        if (!picture && is_from_the_right(letters[0]))
            if (const int arial = lying(kArial); arial >= 0 && std::all_of(letters.begin(), letters.end(), [&](u32 c) { return knows(arial, c); })) return arial;
        const auto file = COOP_MUT("the_system_has_no_fonts") ? std::nullopt : files_.with(letters);
        return file && (file->pictures || !picture) ? made_of(*file) : -1;
    }

    /// The shaper says where the picture of a sign is to be, and the game's text puts it where the numbers of the sign say. So each place has numbers of its own.
    void put_in_place(Made& m, Word& w) {
        const Shaped::Sign& sign = w.shaped.signs[w.next];
        m.drawn.insert(sign.number);
        g::Glyph* glyph = nullptr;
        if (!m.font.live()->TryAddGlyphInternal(sign.number, glyph) || !glyph) return;
        const g::GlyphMetrics own = glyph->m_Metrics();
        const auto fine = [](float v) { return i32(std::lround(v * kFine)); };
        const bool last = w.next + 1 == w.shaped.signs.size();
        const i32 right = fine(sign.left - own.m_HorizontalBearingX - w.at), up = fine(sign.high - own.m_HorizontalBearingY);
        const i32 on = last ? fine(w.shaped.width - w.at) : own.m_HorizontalAdvance > 0 ? right + fine(own.m_HorizontalAdvance) : 0;
        w.at += float(on) / kFine;
        if (const u32 number = number_of(m, sign.number, glyph, right, up, on)) w.seen += char32_t(number);
    }

    u32 number_of(Made& m, u32 sign, g::Glyph* glyph, i32 right, i32 up, i32 on) {
        const auto [at, is_new] = m.numbers.try_emplace({i32(sign), right, up, on}, 0);
        if (!is_new || signs_ == kSigns) return at->second;
        g::GlyphMetrics there = glyph->m_Metrics();
        there.m_HorizontalBearingX += float(right) / kFine;
        there.m_HorizontalBearingY += float(up) / kFine;
        there.m_HorizontalAdvance = float(on) / kFine;
        g::TMP_FontAsset* font = m.font.live();
        const u32 number = COOP_MUT("numbers_that_mean_something") ? (kFirstPlane << 16) + signs_++ : number_of_sign(signs_++);
        font->get_characterLookupTable()->set(number, g::TMP_Character::New(number, font, g::Glyph::New(sign, there, glyph->m_GlyphRect(), glyph->m_Scale(), glyph->m_AtlasIndex())));
        return at->second = number;
    }

    /// The same for a letter with the place that it has by itself. 0: it cannot be.
    u32 number_for(Made& m, u32 c) {
        const u32 sign = m.font.live()->GetGlyphIndex(c);
        g::Glyph* glyph = nullptr;
        if (!sign || !m.font.live()->TryAddGlyphInternal(sign, glyph) || !glyph) return 0;
        return number_of(m, sign, glyph, 0, 0, i32(std::lround(glyph->m_Metrics().m_HorizontalAdvance * kFine)));
    }

    // ---- letters that stand by themselves

    static bool is_of_a_country(u32 c) { return is_of_china(c) || goes_with_china(c); }

    /// The words, and in them the signs of China as they are seen. Every name has those of its own country (letters::alone), and so does what
    /// stands around the names in a line. Nobody has the numbers of the mod's own signs for letters: whoever writes them in his name would see parts of others.
    std::string with_signs_of_china(std::string_view words) {
        if (std::all_of(words.begin(), words.end(), [](char c) { return u8(c) < 0xE2; })) return std::string(words);
        struct Piece {
            std::string text;
            Shapes said = Shapes::Unsaid;
            bool from_the_right = false;
        };
        std::vector<Piece> pieces(1);
        std::vector<size_t> open{0};
        std::vector<std::pair<u32, size_t>> all;  // each letter, and in which piece it is
        while (!words.empty()) {
            const u32 c = take(words);
            if (is_begin(c) || (c == '\n' && open.size() == 1)) {
                if (c == '\n') open.clear();
                open.push_back(pieces.size());
                pieces.push_back({.said = said_by(c)});
            } else if (c == kEnd && open.size() > 1) {
                open.pop_back();
            }
            put(pieces[open.back()].text, c);
            pieces[open.back()].from_the_right |= letters::is_from_the_right(c);
            all.push_back({c, open.back()});
        }
        std::string out;
        for (const auto& [c, at] : all) {
            u32 seen = is_sign(c) && !COOP_MUT("numbers_are_letters") ? kBox : c;
            if (is_of_a_country(c)) {
                const Piece& piece = pieces[at];
                seen = see_letter(c, which_of_china(piece.text, piece.said));
                if (piece.from_the_right && !is_of_china(c)) seen = c;  // a comma has no direction of its own, and a number has one: beside Arabic it stays what it is
            }
            put(out, seen);
        }
        return out;
    }

    /// `of_china`: in the way of which country, or kAlike.
    u32 see_letter(u32 c, int of_china) {
        if (is_always_there(c)) return c;
        const u64 key = c | u64(of_china + 1) << 32;
        if (const auto known = letters_.find(key); known != letters_.end()) return known->second;
        if (!may_go_on()) return c;
        news_ = true;
        u32& seen = letters_[key] = c;  // before anything can go wrong: then it is not tried with every text
        const bool new_files = !files_.looked();
        try {
            seen = find(c, of_china);
        } catch (const il2::Error& e) {
            COOP_ERROR("letters: %s", e.what());
        }
        if (new_files) rest_if_they_were_opened();
        return seen;
    }

    u32 find(u32 c, int of_china) {
        // Behind the game's usual font lies Liberation Sans: Greek, Cyrillic, Hebrew, all of Latin, a few hearts and arrows.
        if (of_china == kAlike && c <= 0xFFFF && has(g::TMP_Settings::get_defaultFontAsset(), c, true)) return c;
        const int font = best_for(c, of_china);
        // Of a number above FFFF the texts see only half, and that can be another letter, also where nobody has this one.
        const bool only_half = c > 0xFFFF && !is_picture(c) && !COOP_MUT("numbers_that_mean_something");
        if (font < 0) {
            // The part of Unicode and not the letter: the log does not say how people call themselves.
            if (const u32 part = c / 0x80; std::find(missing_.begin(), missing_.end(), part) == missing_.end()) {
                missing_.push_back(part);
                COOP_WARN("letters: nothing here has some letters between U+%04X and U+%04X", part * 0x80, part * 0x80 + 0x7F);
            }
            return only_half ? kBox : c;
        }
        // The game's texts look for a letter in one font after the other, and take the first that has it. When that is another one, because somebody was there before with a name of another
        // country or with a sign that only the font of points has, this letter gets a number of its own.
        if (only_half || (first_with(c) != font && !COOP_MUT("as_who_came_first")))
            if (const u32 number = number_for(made_[size_t(font)], c)) return number;
        if (only_half) return kBox;
        has(made_[size_t(font)].font.live(), c, false);  // it is drawn now, and not when a text wants it
        return c;
    }

    /// The font that a letter is to come from, whoever has been there before. -1: nobody has it.
    int best_for(u32 c, int of_china) {
        const bool wide = !is_picture(c) && (is_wide(c) || (c >= 0xFF61 && c <= 0xFFDC));
        std::string letter;
        put(letter, c);
        const int of = of_china != kAlike ? of_china : which_of_china(letter);
        int font = -1;
        const auto is_in = [&](int one) { return (font = one) >= 0 && knows(one, c); };
        const auto system = [&] {
            const char32_t one[] = {char32_t(c)};
            const auto file = COOP_MUT("the_system_has_no_fonts") ? std::nullopt : files_.with({one, 1}, of);
            return file ? made_of(*file, of_china == kAlike) : -1;  // what looks the same in all fonts of a file comes out of the one that is there
        };
        const bool found = wide            ? is_in(system()) || is_in(lying(pixels_of(COOP_MUT("points_are_of_the_mainland") ? 2 : of)))
                           : is_picture(c) ? is_in(system()) || is_in(lying(kIcons))
                                           : is_in(lying(kArial)) || is_in(system());
        // Stars and the like are the same in all fonts of points.
        return found || (of_china == kAlike && is_in(first_with(c))) || is_in(lying(pixels_of(2))) ? font : -1;
    }

    /// In which of them a text finds a letter by itself: those in colour stand before the others (take_in). -1: in none.
    int first_with(u32 c) {
        for (const bool colour : {true, false})
            for (size_t i = 0; i < made_.size(); i++)
                if ((made_[i].file.pictures > 0) == colour && knows(int(i), c) && !(COOP_MUT("points_are_passed_over") && made_[i].file.path.find("pixel") != std::string::npos)) return int(i);
        return -1;
    }

    /// Whether one of them has this letter. Nothing is drawn for that.
    bool knows(int font, u32 c) {
        Made& m = made_[size_t(font)];
        const auto [at, is_new] = m.has.try_emplace(c, false);
        if (is_new) at->second = m.font.live() && m.font.live()->GetGlyphIndex(c) != 0;
        return at->second;
    }
    /// The same of any font of the game's, and the letter is drawn when it has it.
    static bool has(g::TMP_FontAsset* font, u32 c, bool and_those_behind_it) {
        bool other_face = false;
        return il2::alive(font) && g::TMP_FontAssetUtilities::GetCharacterFromFontAsset(c, font, and_those_behind_it, g::FontStyles::Normal, g::FontWeight::Regular, other_face);
    }

    // ---- fonts. Each is opened at the first question; negative: it is not there

    int lying(int which) {
        int& at = lying_[size_t(which)];
        if (at != kNotAsked) return at;
        at = -1;
        const Lying& l = kLying[which];
        auto* file = il2::try_cast<g::Font>(g::Resources::Load(l.path, il2::type_object<g::Font>()));
        if (!il2::alive(file)) COOP_WARN("letters: the game has no font %s", l.path);
        else at = take_in({.file = {l.path}, .size = float(l.drawn)}, g::TMP_FontAsset::CreateFontAsset(file, l.drawn, kAround, g::GlyphRenderMode::SDFAA, kPicture, kPicture), l.what);
        return at;
    }

    /// `any_of_the_file`: another font of the same file that is there already does as well.
    int made_of(const FontFile& file, bool any_of_the_file = false) {
        for (size_t i = 0; i < made_.size(); i++) {
            const bool live = made_[i].font.live() != nullptr;
            if (made_[i].file == file || (any_of_the_file && live && made_[i].file.path == file.path)) return live ? int(i) : -1;
        }
        const int size = file.pictures ? file.pictures : kDrawn;
        g::TMP_FontAsset* font = file.pictures ? g::TMP_FontAsset::CreateFontAsset(file.path, file.face, size, kColourAround, g::GlyphRenderMode::COLOR, kColourPicture, kColourPicture)
                                               : g::TMP_FontAsset::CreateFontAsset(file.path, file.face, size, kAround, g::GlyphRenderMode::SDFAA, kPicture, kPicture);
        return take_in({.file = file, .size = float(size)}, font, "one of the system's");
    }

    /// Where every text of the game looks when its own font does not have a letter.
    int take_in(Made made, g::TMP_FontAsset* font, const char* what) {
        const std::string name = "coop letters: " + made.file.path.substr(made.file.path.rfind('/') + 1);
        if (!il2::alive(font)) {
            COOP_WARN("letters: %s cannot be opened", made.file.path.c_str());
            made_.push_back(std::move(made));
            return -1;
        }
        font->set_name(name);
        // What becomes of letters beside each other the shaper knows. To read it out of a font of twenty thousand signs takes the engine 140 million instructions.
        font->set_getFontFeatures(COOP_MUT("everything_is_read_out_of_a_font"));
        font->set_hideFlags(g::HideFlags::DontUnloadUnusedAsset);
        made.font = il2::Handle<g::TMP_FontAsset>(font);
        const bool colour = made.file.pictures > 0;
        made_.push_back(std::move(made));
        g::TMP_Settings* settings = g::TMP_Settings::get_instance();
        if (!settings->m_fallbackFontAssets()) settings->m_fallbackFontAssets() = il2::List<g::TMP_FontAsset*>::New();
        // The game's usual font is asked last there. What it has comes from it all the same: Greek and Russian do not change when somebody has a Chinese name.
        g::TMP_FontAsset* usual = g::TMP_Settings::get_defaultFontAsset();
        if (il2::alive(usual) && !settings->m_fallbackFontAssets()->Contains(usual) && !COOP_MUT("added_fonts_come_first")) settings->m_fallbackFontAssets()->Insert(0, usual);
        if (!colour) {
            settings->m_fallbackFontAssets()->Add(font);
        } else {
            // Behind those of its kind that are there already: a picture that both have stays the one that it is.
            const int others = int(std::count_if(made_.begin(), made_.end(), [](const Made& m) { return m.file.pictures && m.font.live(); })) - 1;
            settings->m_fallbackFontAssets()->Insert(std::min(1 + others, settings->m_fallbackFontAssets()->size()), font);
            if (!settings->m_EmojiFallbackTextAssets()) settings->m_EmojiFallbackTextAssets() = il2::List<g::TMP_Asset*>::New();
            settings->m_EmojiFallbackTextAssets()->Add(font);
        }
        COOP_INFO("letters: the texts have %s now, %s", name.c_str(), what);
        return int(made_.size()) - 1;
    }
};

Fonts& fonts() {
    static Fonts& all = *new Fonts;  // for good: when the process ends the game is gone before it
    return all;
}

/// The panel cuts names where they really end.
[[maybe_unused]] const bool told = (panel::ask_how_wide_words_are([](View word) { return fonts().width_of(word); }), true);

/// A letter with a loose mark, in a script that nobody shapes: the font has to put the mark above it. Not in texts from the right: there it comes before its letter.
bool has_loose_marks(std::string_view seen) {
    bool mark = false;
    while (!seen.empty()) {
        const u32 c = take(seen);
        if (is_from_the_right(c)) return false;
        mark |= is_mark(c) && !(c >= 0xFE00 && c <= 0xFE0F);
    }
    return mark;
}

}  // namespace

void write(g::TMP_Text* text, std::string_view words) { text->set_text(ready(text, words)); }

bool get_ready(std::string_view words, bool only_ask) {
    if (COOP_MUT("all_letters_in_one_frame")) return true;
    std::string seen;
    return fonts().see(words, only_ask ? 0 : kAtATime, seen);
}

std::string ready(g::TMP_Text* text, std::string_view words) {
    std::string seen;
    fonts().see(words, Fonts::kAll, seen, (int(text->get_fontStyle()) & int(g::FontStyles::UpperCase)) != 0);
    const bool marks = has_loose_marks(seen);
    if (text->get_fontFeatures()->size() != (marks ? 3 : 1)) {
        auto* features = il2::List<g::OTL_FeatureTag>::New();
        features->Add(g::OTL_FeatureTag::kern);
        if (marks) features->Add(g::OTL_FeatureTag::mark), features->Add(g::OTL_FeatureTag::mkmk);
        text->set_fontFeatures(features);
    }
    return seen;
}

std::string ready(std::string_view words) {
    std::string seen;
    fonts().see(words, Fonts::kAll, seen);
    return seen;
}

std::string ready(std::string_view name, size_t bytes) {
    std::string left(name), seen = ready(name);
    while (seen.size() > bytes && !left.empty() && !COOP_MUT("its_beginning_is_cut_off")) {
        panel::drop_last(left);
        seen = ready(left + "…");
    }
    return seen;
}

}  // namespace coop::letters
