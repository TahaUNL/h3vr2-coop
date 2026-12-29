// What is heard here because of my player is told to the others. The hooks report while the game runs; at the end of
// the frame everything goes out together.
#pragma once

#include <array>
#include <vector>

#include "game/sound/diary.hpp"
#include "game/sound/limits.hpp"
#include "game/sound/port.hpp"

namespace coop::sound {

/// Since the start of the session.
struct Counts {
    u32 told = 0, begun = 0;  // short ones and long ones of mine
    u32 swallowed = 0;        // the game wanted to play them here, and somebody else tells them
    u32 too_many = 0;         // of mine, not told
    u32 heard = 0;            // short ones of others, played here
    u32 followed = 0;         // long ones of others, begun here
    u32 far = 0, late = 0;    // of others, not played
    u32 twice = 0;            // not played, because the same was heard here from another machine. A few are collisions of
                              // two things; many would mean that something is told that every machine makes by itself
    u32 for_others = 0;       // of `heard`: he has told what only he was to hear, and something else was played for it (others.hpp)
    u32 his_own = 0;          // the same, and nothing was played
    u32 cried = 0;            // of `told`: cries of my player
    u32 unknown = 0;          // not in this build of the game
    u32 unreadable = 0;
    u32 given_up = 0;         // long ones of others that nobody has ended
};

struct Answer {
    bool play = true;  // false: the hook returns null, which the game allows everywhere
    /// Not 0: the game keeps hold of this one. follows() is to be called with what it has got.
    u32 follow = 0;
};

inline constexpr double kWord = 5;          // seconds; so often it is said that a long sound still goes on
inline constexpr double kRingsOut = 1.5;    // seconds for a sound of mine whose thing is asleep or gone
inline constexpr double kStranger = 3;      // seconds; an enemy gets his entity a moment after he has begun to hum
inline constexpr float kNearItem = 0.4f;    // metres between a place without an object and the item it belongs to,
inline constexpr float kNearHand = 0.6f;    // or the hand

class Mouth {
public:
    Mouth(const Table& table, Port& port, Memory& memory, Counts& counts, Diary& diary)
        : table_(table), port_(port), memory_(memory), counts_(counts), diary_(diary) {}

    /// Another world, or the end of the session. What the game keeps playing is its own business.
    void clear();
    /// I tell nothing any more, but the others play on: for them everything of mine that goes on ends now.
    void take_leave();
    void left(rep::PeerId);

    // ---- from the hooks
    /// Audio.PlaySound.
    Answer asks(const Made&);
    void follows(u32 follow, Voice);
    /// PlayingSound.Stop, of whichever voice.
    void stopped(Voice);
    /// PlayingSound.SetParameterByName, of whichever voice.
    void turned(Voice, Dial, float value);
    /// ObjectImpacts.QueueObjectImpactSound: the script of `thing` reports that it has met `other`. False: the original
    /// is not to be called.
    bool clashes(Object thing, Object other, Vec3 at);

    /// A sound of the mod's own.
    void tell(const Sound&);
    /// Audio.PlaySound would have been called with this if somebody were not speaking with my player just now. The others hear it, and I do not.
    void for_others(const Made&);

    /// The end of the frame.
    void late(double now, bool network_tick);

private:
    struct Mark {  // a collision that will be played later in this frame
        Vec3 at;
        rep::EntityId thing, other;
    };
    struct Own {   // a sound of mine that goes on
        u32 number;
        Sound sound;
        Voice voice = 0;
        bool told = false, cut = false;
        Dials dials_told;
        double word = 0;      // when it was last spoken of
        double stranded = 0;  // since when nobody is left who would end it
        Object stranger = 0;  // not 0: nobody knows this object, but it can turn out to be an enemy
        double since = 0;     // when that was asked first
    };
    Verdict find_out(const Made&, Sound&, u16 roles, bool& stranger);
    /// Null: there are too many.
    Own* follow(Sound&&, Object stranger);
    void listen_in();
    void look_at_own(double now, bool network_tick);
    bool look_at(Own&, double now, bool network_tick);
    void greet_newcomers();
    void send(std::span<const News>, rep::Audience);

    const Table& table_;
    Port& port_;
    Memory& memory_;
    Counts& counts_;
    Diary& diary_;
    Limits limits_;

    Source::Is from_ = Source::Is::Nowhere;  // what the last sound that was asked about came from
    std::vector<Mark> marks_;
    std::vector<Sound> sounds_;  // of this frame
    std::vector<Own> own_;
    u32 number_ = 0;
    bool listening_ = false;     // everything that goes on here has been looked at
    std::vector<std::pair<Made, Voice>> running_;
    std::array<bool, rep::kMaxPeers> here_{};
    std::vector<News> news_;
    std::vector<Voice> to_end_;
    std::vector<u8> bytes_;
};

}  // namespace coop::sound
