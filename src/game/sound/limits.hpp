// How much one machine tells the others at most, and which sounds are the same one heard twice (docs/SOUND.md, 3 and 4).
// Nothing here changes what my own player hears of what he does.
#pragma once

#include <array>
#include <vector>

#include "game/sound/messages.hpp"

namespace coop::sound {

inline constexpr double kSameAgain = 0.03;     // seconds between two of the same sound from the same thing
inline constexpr double kClashesOfOne = 6;     // a second, for one thing
inline constexpr double kClashesOfAll = 25;    // a second
inline constexpr size_t kMostAtOnce = 40;      // sounds of all kinds …
inline constexpr double kAtOnce = 0.1;         // … in so many seconds

/// So many per second, and as many at once.
class Bucket {
public:
    explicit Bucket(double per_second) : per_second_(per_second), left_(per_second) {}
    bool take(double now);

private:
    double per_second_, left_, at_ = 0;
};

/// Of the sender. Times are those of his own clock.
class Limits {
public:
    void clear() { *this = {}; }
    /// Takes out what is too much, and counts the rest as told. Of what is too much in all the oldest goes first.
    /// Returns how many went.
    size_t thin_out(std::vector<Sound>& sounds, double now);

private:
    bool too_soon(const Sound&, double now);
    bool too_many_clashes(const Sound&, double now);

    struct Last {
        Event event;
        u64 line;
        rep::EntityId from;
        int part;
        Vec3 place;
        double at;
    };
    struct Thing {
        rep::EntityId id;
        Bucket bucket;
        double at;
    };
    std::vector<Last> last_;
    std::vector<Thing> things_;
    Bucket clashes_{kClashesOfAll};
    std::array<double, kMostAtOnce> told_{};  // when; a ring, the oldest at next_
    size_t next_ = 0;
};

/// What was heard here a moment ago, of whatever origin. Two machines can make the same sound: when my thing hits his,
/// both games hear a collision. And should something of the level or an enemy, which every machine has at the same
/// place, be heard by a machine's own game and be told as well, then it is there twice: nobody can try that out before
/// the first evening of play, so it is caught here. Two players who strike at the same moment are two.
/// A bullet that hits a player is heard here where it is seen to hit him, and his own game says the same with a sound of
/// his armour: once is enough.
class Memory {
public:
    static constexpr double kSameTime = 0.4;    // seconds of the common clock
    static constexpr float kSamePlace = 0.3f;   // metres
    static constexpr float kSameHit = 1;        // he has moved on since he was seen there

    explicit Memory(const Table& table) : table_(table) {}
    void clear() { heard_.clear(); }
    /// `time`: when it was made, by the clock that all share. `by`: on which machine.
    void note(const Sound&, double time, rep::PeerId by);
    /// Another machine has made this one too, and it was heard here.
    bool knows(const Sound&, double time, rep::PeerId by) const;
    size_t size() const { return heard_.size(); }

private:
    struct Heard {
        Event event;
        u64 line;
        Vec3 at;
        rep::EntityId one, other;  // that have collided; none: something else
        double time;
        rep::PeerId by;
    };
    const Table& table_;
    std::vector<Heard> heard_;
};

}  // namespace coop::sound
