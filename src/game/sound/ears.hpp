// What the others tell is played here, at the moment for which they are seen and from the place where the thing is
// seen that makes it (docs/SOUND.md, section 4).
#pragma once

#include <array>
#include <vector>

#include "game/sound/mouth.hpp"
#include "game/sound/others.hpp"

namespace coop::sound {

inline constexpr float kFarthestClash = 25, kFarthest = 60;  // metres; beyond that nobody can hear it
inline constexpr float kAstray = 2;           // metres; a thing that is shown so far from its sound is not there yet
inline constexpr double kTooLate = 0.3;       // seconds; a click after that would be heard as another one
inline constexpr double kNoWord = 12;         // seconds without news of a long sound: it ends. He speaks of it every kWord
inline constexpr double kRingsOn = 4;         // seconds for one that is over at its maker's: it began later here, and his
                                              // may have ended early because he is far away from it
inline constexpr double kLongestShort = 20;   // seconds; one that was thought to end by itself does not
inline constexpr int kMostInAFrame = 24;      // after a gap in the network they come in heaps

class Ears {
public:
    Ears(const Table& table, Port& port, Memory& memory, Counts& counts, Diary& diary);

    /// Everything of the others falls silent: their world is over, or the scene goes.
    void clear();
    void left(rep::PeerId);
    void silent(rep::PeerId, bool);

    /// From inside Replicator::receive(): only takes notes.
    void event(rep::EventKind, Bytes, rep::PeerId from, double time);
    /// Once per frame, after the things of this frame have their places.
    void update(double now);
    /// A sound of the mod's own.
    void play(const Sound&);

private:
    struct Waiting {
        rep::PeerId by;
        double time;
        Sound sound;
        Event his;  // what he has told, when only he was to hear that and `sound` stands in for it
    };
    struct Due {
        rep::PeerId by;
        double time;
        News news;
    };
    struct Playing {
        Voice voice;
        int speaker;  // -1: none
        rep::EntityId from;
        int part;
        double since;
        bool held;    // belongs to one of held_
        bool speaks;  // comes from somebody's mouth
    };
    struct Held {     // a long one of somebody else
        rep::PeerId by;
        u32 number;
        double time;
        Sound sound;
        enum class State : u8 {
            Begins,
            Sounds,
            Rests,    // it was silent here before its owner ended it; or it could not be played
            Muted,    // nothing is heard of him: until he speaks of it again
        } state = State::Begins;
        Voice voice = 0;
        double word = 0;  // when he last spoke of it
        double ends = 0;  // not 0: he has said that it is over, and it may ring out until then
    };

    void look_at_clocks();
    void follow_things();
    void hear_news();
    void hear(const Due&);
    void look_at_held();
    bool look_at(Held&);
    void play_waiting();
    /// Nobody says two things at once. False: he is still speaking, and this can be left unsaid.
    bool may_speak(const Sound&);
    /// False: it is not to be played.
    bool may_play(const Sound&, rep::PeerId by, double time, Vec3 at, bool held);
    /// Where it is to be heard, and whether it goes with its thing.
    struct Spot {
        Pose at;
        bool with_it = false;
    };
    Spot spot(const Sound&, bool held);
    Voice begin(const Sound&, const Spot&, bool held);
    void silence(Held&);
    void release(const Playing&);
    bool known(const Event&);
    /// What this build of the game thinks of an event. Below kNotAsked: it has thrown instead of an answer; above
    /// kFine: it has thrown when it was to play it.
    static constexpr signed char kNotAsked = -1, kUnknown = 0, kFine = 1;
    signed char& standing(const Event&);

    const Table& table_;
    Port& port_;
    Memory& memory_;
    Counts& counts_;
    Diary& diary_;
    double now_ = 0;

    std::vector<Waiting> waiting_;  // by time
    std::vector<Due> news_;         // as they came
    std::vector<Held> held_;
    std::vector<Playing> playing_;
    u64 speakers_ = 0;              // taken
    std::array<double, rep::kMaxPeers> shown_{};  // the moment of each that is shown now
    std::vector<signed char> standing_;                  // for each row of the table
    std::vector<std::pair<Event, signed char>> others_;  // not in the table
    std::vector<Voice> to_end_;
    u32 tensions_ = 0;

    std::vector<Sound> sounds_in_;
    std::vector<News> news_in_;
};

}  // namespace coop::sound
