// What may be done outside the campaign when others are there, as data, and three rules that stand for functions of the
// game: what a death ends, what the practical range may destroy.
#pragma once

#include <vector>

#include "base/types.hpp"

namespace coop::ranges {

/// Whose machine this is. A host without anybody else plays the stock game.
enum class Who : u8 { Alone, Host, Guest };

/// Something that the player, or the game by itself, is about to do.
enum class Wish : u8 {
    Timed,       // start or restart a timed challenge
    Course,      // the same for a course of the practical shooting range
    SavedScene,  // load one from the vault
    Scenario,    // put out what a sandbox begins with
    Dispense,    // fill up a dispenser that does it by itself
};
inline constexpr int kWishes = 5;

struct Answer {
    bool yes = true;
    const char* text = nullptr;  // why not, for the player. Null: he has not asked for it
};
Answer answer(Wish, Who);

/// The challenge that is chosen on the panel of the range, if there is one.
struct Chosen {
    bool any = false;
    bool course = false;   // of the practical shooting range; else a timed one
    bool running = false;  // it is this one that runs
    bool card = false;     // its result hangs in front of the player, and he has not put it away yet
};
enum class End : u8 {
    Nothing,
    FailTimed,
    FailCourse,
    AbandonTimed,
    AbandonCourse,
    PutCardAway,  // as soon as he is free: it hangs where he was, and until it is gone nothing is tidied up
};
/// The local player has died, or was put back to where he started. Stands for Challenge_Manager.OnPlayerDie and
/// ResetPlayer, which throw when no challenge is chosen or runs: he would stay dead, or blind, for ever.
End on_death(const Chosen&);
End on_reset(const Chosen&);

/// Names an object of the game; the glue knows which. Never used twice.
using ThingId = i32;

/// Stands for PracticalShootingChallenge.ResetPlayerKit, which destroys every gun, magazine and attachment of the scene:
/// at its start fifteen times, and at both ends of a course.
class Kit {
public:
    struct Sweep {
        bool stock = false;           // the game's own way: nobody else is here
        std::vector<ThingId> things;  // else only these
    };

    /// A course begins, or was called off: the sweep that follows makes room for what it gives out.
    void sets_up(bool now) { sets_up_ = now; }
    bool setting_up() const { return sets_up_; }
    /// This is what the player has on him right after a course has given him his kit.
    void given(std::vector<ThingId> things) { given_ = std::move(things); }
    /// The course is about to end, and this is what he carries: the game is about to open his hands, and gives him what he had before
    /// in place of all of it.
    void goes(const std::vector<ThingId>& carried);
    /// `carried`: guns, magazines, attachments and what else he has in his hands now; needed only while a course sets up, when the
    /// game has just written them down to give them back at the end.
    Sweep sweep(Who, const std::vector<ThingId>& carried);
    void clear() { *this = {}; }

private:
    bool sets_up_ = false;
    std::vector<ThingId> given_;
};

}  // namespace coop::ranges
