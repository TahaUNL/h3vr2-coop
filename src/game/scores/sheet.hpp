// The sheet that lies on the screen of a terminal when he is about to go in and his score will not count: what it says and which ways
// it offers, as plain data. And the short texts afterwards.
#pragma once

#include <string>

#include "game/panel/view_model.hpp"
#include "mod/score_gate.hpp"

namespace coop::scores {

/// Where somebody goes in for a score that a leaderboard knows.
enum class Door : u8 {
    Daily,      // the lever for the daily run
    Range,      // the lever to one of the two ranges with leaderboards
    Challenge,  // "Start Challenge" on the panel in one of them
};

/// Why it will not count. The first one that is true is said.
enum class Reason : u8 {
    None,        // it will
    DayPlayed,   // he has had his run of this day. It brings him no experience either (decided 12-27)
    DayBegun,    // he has been in its level, and that never came to its results: it still brings him all of that
    DayUnknown,  // the book of the days cannot be read
    Others,      // they are here, or would be there
    Lost,        // the way back to a lost host is looked for
    Open,
    Mod,
    // Of the range in which he stands, for a challenge that begins there:
    WasOthers,
    WasLost,
    WasOpen,
    WasMod,
};

struct Sheet {
    Door door = Door::Daily;
    Reason reason = Reason::None;
    /// It counts if he goes without the mod.
    bool counts_without = false;
    /// For the daily run: is it for others as well? Each of them has an attempt of his own.
    bool with_others = false;
    /// "Do not show this again."
    bool ticked = false;
};

/// Every sheet has this height, and each button its place on it, whether the others are there or not: what lies under his ray stays what it is when
/// somebody comes or goes in the moment in which he pulls the trigger.
inline constexpr float kSheetHeight = 84.8f;
panel::View draw(const Sheet& sheet);

/// The end of "Not sent to the leaderboard."
const char* why_not_sent(const mod::ScoreGate::Answer& answer, bool book_readable);

/// The page of the daily run in the hub: how it stands with the day that is shown, as the game says it.
enum class DayIs : u8 { Finished, Unfinished, Unplayed, Missed };
struct DayWords {
    const char* title;
    const char* text;  // where the page has a place for one
};
/// Of a day that is in our book: nothing of it was sent. Null: what the game says is right.
/// `pays`: a run of it would still bring him experience.
const DayWords* words_for(DayIs is, bool in_our_book, bool pays);

/// At its results, where the bar for the experience would be. (What he gets for a work order comes all the same.)
inline constexpr const char* kNoExperience = "No experience for this level: you had played this daily run before.";

}  // namespace coop::scores
