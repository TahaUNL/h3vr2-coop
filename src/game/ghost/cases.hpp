// Spent cases that a gun throws out. They are not items: every machine lets one fall where one has left. A bolt that throws them out by
// itself counts them for the others (Thrown). What is taken or falls out of a chamber, a cylinder or a bolt that is worked by hand is
// seen for long enough to be missed when it is gone.
#pragma once

#include <array>
#include <vector>

#include "game/ghost/state.hpp"

namespace coop::ghost {

struct SpentCase {
    Item type = kNoItem;
    int place = 0;  // of the round, as in GhostState::rounds
    Pose pose;      // where it was last, relative to the item
};

class CaseWatch {
public:
    /// What comes next is no change: a new picture. Only what has been counted since a moment ago is one.
    void forget() { known_ = false; }
    /// The rounds as they are shown at `time`. Adds the cases that have left since the last call. A case that goes from
    /// the chamber to the bolt has not left; the news about the two can come one after the other, and that it was on the bolt can be
    /// missed: then the count says it.
    void look(double time, const std::array<RoundState, size_t(kMostRounds)>& rounds, std::vector<SpentCase>& thrown);

private:
    struct Move {
        SpentCase round;
        double time;
    };
    bool known_ = false;
    double looked_at_ = -1e9;
    bool counts_ = false;  // a bolt of this gun has counted: what leaves the chamber has most likely gone there
    std::array<RoundState, size_t(kMostRounds)> before_;
    std::vector<Move> gone_, come_;
};

}  // namespace coop::ghost
