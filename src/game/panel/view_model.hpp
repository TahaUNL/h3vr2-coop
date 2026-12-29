// What the co-op panel in the wrist menu shows, or a sheet at a terminal (game/scores), as plain data: made by the model,
// drawn by the view. The parts stand below each other in the order of this struct; one that is empty is not there.
#pragma once

#include <iterator>
#include <string>
#include <vector>

#include "base/types.hpp"

namespace coop::panel {

// ---- sizes in units of the wrist menu's canvas (one is about 2 mm)

inline constexpr int kMostTitleLines = 3, kMostInfoLines = 4, kMostButtons = 4, kMostRows = 9, kMostFoot = 2;
inline constexpr float kPanelWidth = 62, kPanelHeight = 102;            // the height is a limit
inline constexpr float kInset = 2;                                      // of the scroll view in the panel, on every side
inline constexpr int kLeft = 3, kRight = 4, kTop = 3, kBottom = 3;      // margins of the content
inline constexpr float kSpacing = 1, kGap = 2;                          // between all parts; before a new section
inline constexpr float kRoom = kPanelWidth - 2 * kInset - kLeft - kRight;  // for a line of text
inline constexpr float kTitleFont = 4.2f, kSmallFont = 3.6f, kButtonFont = 4.5f, kEntryFont = 6.5f;
inline constexpr float kSmallestFont = 3, kSmallestEntryFont = 4;       // where a text has to be read to its last letter
inline constexpr float kLineHeight = 1.35f;                             // times the font size
inline constexpr float kButtonWidth = 44, kButtonHeight = 9;
inline constexpr float kRowHeight = 8, kRowLine = 0.3f, kRowMargin = 1;  // the line is between two rows
inline constexpr float kSmallButtonWidth = 15, kSmallButtonHeight = 6;   // in a row, with the small font
inline constexpr float kTightRowHeight = kSmallButtonHeight + kSpacing - kRowLine;  // its buttons are as far apart as keys are
inline constexpr float kKeyWidth = 16, kKeyHeight = 8;
inline constexpr int kLettersInARow = 6, kLetterRows = 7;
inline constexpr float kLetterWidth = (kRoom - float(kLettersInARow - 1) * kSpacing) / float(kLettersInARow), kLetterHeight = 6.3f;
inline constexpr float kFootWidth = 24, kFootHeight = 8;
inline constexpr float kTickWidth = 8;                                   // of the box that can be ticked; as high as a small button
inline constexpr float kLabelMargin = 1;                                 // between a label and the edge of its button

// ----

/// What a press means. The view hands back the command of the button that was pressed.
struct Command {
    enum class What : u8 {
        None,
        Host,         // number: 0, or kAllTheSame
        OpenAddress,
        OpenSearch,
        OpenOptions,
        Back,
        Cancel,       // a try to get in, or the start of a game
        AskLeave,
        Leave,
        GiveUpHost,   // who is away, or lost
        AskKick,      // number: the player
        Kick,         // number: the player
        Key,          // number: 0 to 9, or kDot (a colon behind a whole address), kDelete, kShift
        JoinAddress,  // the one that was typed
        JoinGame,     // text: address of a game that was found, or of a host from before
        Join,         // text: the address. He knows what it costs him: a run of his own, or a score that would have counted
        OpenName,
        Letter,       // text: what it writes into the name
        SaveName,     // the one that was typed
        OwnBody,      // number: 1 on, 0 off
        FriendlyFire, // number: 1 on, 0 off
        Respawns,     // number: of run::Respawns
        ModAlone,     // number: 1 on, 0 off, or kAllTheSame: on
        ScoreNote,    // number: 1 on, 0 off
        Streamer,     // number: 1 on, 0 off
        Show,         // what is hidden on this page. number: 1 for ten seconds, 0 not any more
        SwitchOn,     // text: name of the feature
        OpenRun,      // the one that goes on another day
        StopWaiting,  // for its host
        WaitForHost,
        AskGoOn,
        GoOn,         // with it from here, without its host. number: 0, or kAllTheSame
        AskForget,
        Forget,       // that run
        // On a sheet at a terminal, and nowhere in the panel:
        GoWithout,    // in, without the mod
        GoAnyway,
        GoBack,
        Tick,
    };
    static constexpr int kDot = 10, kDelete = 11, kShift = 12;
    static constexpr int kAllTheSame = 2;  // he has read that his score does not count then

    What what = What::None;
    int number = 0;
    std::string text;
    friend bool operator==(const Command&, const Command&) = default;
};

struct Button {
    std::string label;  // empty: there is no button
    Command command;
    friend bool operator==(const Button&, const Button&) = default;
};

/// One line of a list: a name, something about it in a weaker colour, and at most one small button.
struct Row {
    std::string name;
    std::string detail;
    Button button;
    float font = kSmallFont;
    friend bool operator==(const Row&, const Row&) = default;
};

/// A small box with a cross in it or without, and what that means.
struct Tick {
    std::string label;  // empty: there is none
    bool on = false;
    Command command;
    friend bool operator==(const Tick&, const Tick&) = default;
};

struct View {
    enum class Keys : u8 {
        None,
        Numbers,  // 3 x 4: 1 to 9, dot or colon, 0, delete
        Letters,  // the English alphabet, the digits and three signs; below them shift, a blank, delete
    };

    bool open = false;
    std::string title;              // large, up to kMostTitleLines lines
    int title_lines = 1;            // room for so many, also when there are fewer: what stands below does not move
    std::string info;               // small, up to kMostInfoLines lines
    int info_lines = 0;             // the same for these
    std::vector<Row> hidden;        // what would be a line of these, and is hidden: each with the button that shows it
    std::vector<Button> buttons;    // large, one below the other. In the place of one without a label there is nothing
    std::string heading;            // small, above the list
    std::vector<Row> rows;
    float row_height = kRowHeight;
    std::string background;         // small and weak, without a box
    std::string entry;              // what is being typed, very large
    float entry_size = 0;           // of its font
    Keys keys = Keys::None;
    bool capitals = false;          // what the letters write
    std::vector<Button> foot;       // side by side at the bottom, centred
    Tick tick;
    friend bool operator==(const View&, const View&) = default;
};

// The keys in the order in which they are laid out, row by row.
inline constexpr int kKeys[12] = {1, 2, 3, 4, 5, 6, 7, 8, 9, Command::kDot, 0, Command::kDelete};
const char* key_label(int key);

struct Letter {
    const char *small, *capital;
};
/// For everybody the same keys. A name can hold any letter of any language all the same: who wants others than these writes it before he puts on
/// the headset, and here it stays as it is. The last row has fewer keys, which are as wide as those below it.
inline constexpr Letter kLetters[] = {
    {"a", "A"}, {"b", "B"}, {"c", "C"}, {"d", "D"}, {"e", "E"}, {"f", "F"},  //
    {"g", "G"}, {"h", "H"}, {"i", "I"}, {"j", "J"}, {"k", "K"}, {"l", "L"},  //
    {"m", "M"}, {"n", "N"}, {"o", "O"}, {"p", "P"}, {"q", "Q"}, {"r", "R"},  //
    {"s", "S"}, {"t", "T"}, {"u", "U"}, {"v", "V"}, {"w", "W"}, {"x", "X"},  //
    {"y", "Y"}, {"z", "Z"}, {"1", "1"}, {"2", "2"}, {"3", "3"}, {"4", "4"},  //
    {"5", "5"}, {"6", "6"}, {"7", "7"}, {"8", "8"}, {"9", "9"}, {"0", "0"},  //
    {"-", "-"}, {"_", "_"}, {".", "."},
};
inline constexpr int kSignsInARow = 3;
static_assert(std::size(kLetters) == size_t((kLetterRows - 1) * kLettersInARow + kSignsInARow));
/// The row below them: shift, a blank, delete.
inline constexpr int kKeysOfAName = int(std::size(kLetters)) + 3;

/// Room for name and detail together: up to the button, or the whole row when it has none.
float row_room(const Row& row);
/// Name and detail in one line, with this between them.
inline constexpr const char* kRowBlank = "  ";
/// Of the whole panel, before it is limited (layout.cpp).
float height(const View& view);

}  // namespace coop::panel
