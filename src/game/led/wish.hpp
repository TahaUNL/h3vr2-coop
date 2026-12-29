// What the hand of a guest wants, for the host's game: where it would have the thing that it holds, and when it saw what it strikes at. Goes over
// with every network tick while the thing is near somebody, as a value that is streamed: some of them are lost, and the newest counts.
#pragma once

#include <optional>
#include <vector>

#include "base/math.hpp"
#include "base/types.hpp"
#include "rep/interp.hpp"

namespace coop::led {

/// By how much he strikes harder than others. The host's own player is another one.
struct Powers {
    float meat = 0;    // Muscle Meat, as strong as the game says; 0: he has none
    float weight = 1;  // the melee share of his weight class
    friend bool operator==(const Powers&, const Powers&) = default;
};

struct Wish {
    Pose place;        // world. The pose that the game's own hand would pull the thing to
    double saw = 0;    // the moment of the host's clock whose picture he had before his eyes
    Vec3 centre;       // the centre of mass, in the space of the thing: the grip. Of a bare hand: where that of his game is, which something solid may have stopped on the way
    float hand = 0;    // m/s, of the hand by itself (docs/COMBAT.md, 7: a still hand)
    bool held = true;  // else it flies, thrown: then `velocity` and `spin` count
    bool in = false;   // a blade of it is in somebody
    bool grip = false; // of a bare hand: it is a fist
    bool loose = false;  // he has taken it where it has no grip. Else the game brings the grip of it, its centre of mass, into his palm, however it is turned (InteractionHand.TargetItemPosition)
    bool over = false; // the last word for now: nobody is near it any more
    /// Changes with every word: the registry does not send the same bytes twice, and a hand that keeps still would be one of which nothing is heard.
    bool beat = false;
    Vec3 velocity, spin;
    /// How often he was put somewhere else at once with it in his hand (a turn or a step by stick, a teleport). A new number: nothing between the
    /// place before and the one behind it was ever wanted.
    u8 leaps = 0;
    struct Leap {
        Pose from, to;  // of the thing, world
        friend bool operator==(const Leap&, const Leap&) = default;
    };
    /// The last of them, as long as somebody may not have heard of it.
    std::optional<Leap> leap;
    /// Told now and then. None: as before.
    std::optional<Powers> powers;
};

/// What the playback shows between two of them.
Wish blend(const rep::Stretch<Wish>&);

/// Appends to `out`. `said`: the moment of the host's clock at which it is said, the time of the stream value. False, and nothing is written:
/// there is a number in it that is none.
bool write(std::vector<u8>& out, const Wish&, double said);
/// False: nothing of `out` may be used.
bool read(Bytes, double said, Wish& out);

}  // namespace coop::led
