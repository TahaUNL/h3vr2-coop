// The letters of all languages, as far as the mod has to know them: which of them are one sign to the eye, which are written from right to left and join
// their neighbours, which differ only in being capitals. Everything here is about UTF-8 text; nothing knows the game.
#pragma once

#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "base/types.hpp"

namespace coop::letters {

/// Takes one character off the front. What is not valid UTF-8 comes as U+FFFD.
u32 take(std::string_view& text);
void put(std::string& out, u32 c);

// ---- what the eye takes for one sign: a letter with the marks above and below it, a flag, a picture of several

/// How many bytes the first one has. 0 for an empty text.
size_t first_sign(std::string_view text);
/// Where the last one begins.
size_t last_sign(std::string_view text);
/// Written above, below or behind the letter before it, and no sign of its own.
bool is_mark(u32 c);
/// One of those marks that stand above or below each other, as many as there are: not what says something about a picture.
bool piles_up(u32 c);
/// An emoji or another small picture.
bool is_picture(u32 c);
/// The signs that China, Japan and Korea share, and draw in different ways.
bool is_of_china(u32 c);
/// None of them, and drawn in the way of the country all the same: the commas, full stops and question marks of these countries, and small signs in a circle or in brackets. They go along with
/// the name in which they stand; whose it is hangs on none of them (docs/MOD.md, 6a).
bool goes_with_china(u32 c);

/// Whose shapes they are to have in a name. The signs do not say it, so it stands beside the name, one word for all of it, and goes wherever the name goes. The
/// numbers are those on the wire. Unsaid: nobody has said it, and what else stands in the name decides.
enum class Shapes : u8 { Unsaid, Japan, Korea, China, Taiwan, HongKong };
/// As it stands in coop.cfg, in small letters. Empty: Unsaid.
std::string_view word_for(Shapes shapes);
/// Unsaid for everything that is none of them.
Shapes shapes_from(std::string_view word);
Shapes shapes_from(u8 number);

/// What somebody is called, for whoever hands it on.
struct Name {
    std::string text;
    Shapes shapes = Shapes::Unsaid;
    bool operator==(const Name&) const = default;
};
/// It takes the room of two letters: Chinese, Japanese, Korean, pictures.
bool is_wide(u32 c);

/// The text, or as many whole signs from its beginning as have room, with "…" behind them. Wide ones count twice, marks not at all.
std::string cut(std::string_view text, size_t letters);

// ---- joiners: they cannot be seen, but the letters beside them look different because of them

/// The third is of Mongolian: behind it stands the last vowel of a word, apart from the others.
constexpr u32 kApart = 0x200C, kTogether = 0x200D, kLastApart = 0x180E;
bool is_joiner(u32 c);
/// Whether one of them, or a sign for "in colour" (U+FE0F), means something between these.
bool has_a_meaning(u32 before, u32 joiner, u32 after);
/// Takes joiners off the end that mean nothing there, because what they stood before is gone.
void drop_idle_joiners(std::string& text);

/// Behind a black flag: which part of a country it is for, England, Scotland or Wales, in letters that nobody sees. How many bytes; 0: nothing of that kind.
size_t which_part(std::string_view behind_the_flag);

/// A letter or a mark of the scripts of India and their neighbours, Burmese and Khmer; and the mark that binds the consonant before it to the one behind it.
/// That of Sinhala does it only with a joiner behind it.
bool is_of_india(u32 c);
bool binds(u32 c);
constexpr u32 kBindsOnlyWithAJoiner = 0xDCA;

// ---- capitals

/// The small one of a letter in any script that has both. "ı", "i", "I" and "İ" are one: which of them belong together is a matter of the
/// language. So are the vowels of Greek with and without their accent, which capitals do not carry.
u32 small(u32 c);
/// The capital that the game's messages are to have, of a script whose words the shaper gets: the texts themselves make those of all others. Only Armenian has some
/// that the game knows.
u32 capital(u32 c);

// ---- right to left

/// Hebrew, Arabic and the others that are written from right to left.
bool is_from_the_right(u32 c);

/// A name for the middle of a sentence. It keeps to itself: neither what stands around it nor a number behind it is drawn into its direction, and it is none
/// of the two that end it; and its Chinese signs have the shapes that are said, else those that its own letters say, whatever other names stand in the line. Only
/// game/letters and as_seen() understand what this puts around it; a text without letters from the right and without Chinese signs stays as it is, and so does one that is alone already.
std::string alone(std::string_view name, Shapes shapes = Shapes::Unsaid);
/// The same for what somebody is called, or the beginning of it, in a sentence that is told. The log takes it out of the sentence again: it knows it by lately().
std::string called(std::string_view name, Shapes shapes);
inline std::string alone(const Name& name) { return called(name.text, name.shapes); }
/// The names that called() has had last, as they are written.
const std::vector<std::string>& lately();
/// The text without anything that alone() has put into it: for a file, and to see whether two names look the same.
std::string as_written(std::string_view text);
/// What is said about a name, for what he makes out of it with the keys of the panel. They write none of these signs, so each one in it is still of the old name: it holds for as long as
/// one of them is left.
Shapes still_said(std::string_view name, Shapes shapes);
/// What alone() puts around a text. Its beginning says whose shapes it is to have. They stand in no name (net::clean_name) and in no file (as_written), nobody sees them, and they never leave this process.
constexpr u32 kBegin = 0x2068, kEnd = 0x2069;
constexpr u32 begin_of(Shapes shapes) { return shapes == Shapes::Unsaid ? kBegin : 0xFFF0 + u32(shapes); }
constexpr Shapes said_by(u32 begin) { return begin > 0xFFF0 && begin <= 0xFFF0 + u32(Shapes::HongKong) ? Shapes(begin - 0xFFF0) : Shapes::Unsaid; }
constexpr bool is_begin(u32 c) { return c == kBegin || said_by(c) != Shapes::Unsaid; }

/// In Arabic, in the scripts of India and in many others a letter looks different beside other letters, or stands before or above them. Such a word is laid out as
/// a whole by a program that knows how (game/letters), and so is a picture of several. It gives back what stands for the word in the game's texts, from left to
/// right as it is seen, whatever the script. False: it cannot, and the letters stay as they are.
using Shape = std::function<bool(std::u32string_view word, std::u32string& seen)>;

/// Every sign in the place in which it is seen, from left to right, for texts of the game: they put one letter behind the other, whatever the script. What
/// alone() has put in is gone. Each line for itself. There is no "<" in it that was not in the text: one that has been turned round is another sign.
std::string as_seen(std::string_view text, const Shape& shape = {});
/// The words of a text that are to be shaped, and everything else character by character, in the order in which they are read.
void each_part(std::string_view text, const std::function<void(std::u32string_view part, bool is_word)>& f);

}  // namespace coop::letters
