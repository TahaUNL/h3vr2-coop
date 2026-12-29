// What stands before the eyes of a dead player: which death it was, how long it takes, who is still up; or that he is out, and whom he watches.
#pragma once

#include <string>
#include <vector>

#include "game/run/run.hpp"

namespace coop::scene {

struct Sign {
    run::Death death;
    int price = 0;        // of this death in points, 0 or below. 0: nobody counts here
    std::vector<std::string> up;  // the names of those who live (letters::alone); empty: nobody is there yet
    std::string watched;  // whom he stands beside; empty: nobody
    bool host = false;

    /// Another one has to be written.
    bool operator==(const Sign& other) const {
        return death.dead == other.death.dead && death.out == other.death.out && seconds() == other.seconds() && watched == other.watched;
    }
    /// That are written there. -1: there is no sign, or none on it.
    int seconds() const;
    bool there() const { return death.dead && !death.stock; }

    /// In the units of the game's sign: how large it is, how much room a line has on it, and the sizes of letters. The game breaks no line of it.
    static constexpr float kBoardWide = 210, kBoardHigh = 88, kRoom = 202, kHeading = 32, kPlain = kHeading * 0.5f, kFine = kHeading * 0.4f;
    struct Line {
        std::string text;
        float size = 0;
        std::string aside = {};  // fine, behind it
    };
    /// From the top. Each of them has room: what is long is written small, and a name that is still too long is cut.
    std::vector<Line> lines() const;
    /// All of them, with the marks of the game's text. A name is no mark.
    std::string text() const;
    float height() const;
};

}  // namespace coop::scene
