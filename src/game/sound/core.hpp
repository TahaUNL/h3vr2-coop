// All decisions about what is heard on which machine (docs/SOUND.md). Knows no class of the game: what it needs is
// behind Port.
//
//     hooks: asks … follows, clashes, stopped, turned     what the game wants to play here
//     event():   from inside Replicator::receive(), only takes notes
//     update():  what the others have told is played, and follows the things that it comes from
//     late():    what was heard here because of my player is told
#pragma once

#include <string>

#include "game/sound/ears.hpp"
#include "game/sound/mouth.hpp"

namespace coop::sound {

/// Metres between an enemy and the nearest player for whom he says something (SosigBrain.IsInRangeForSpeech).
inline constexpr float kEarshot = 40;

class Core {
public:
    /// Both must outlive it.
    Core(const Table&, Port&);

    // ---- life
    void session_started();
    /// `goes_on`: only this feature stops, and the others play on.
    void session_ended(bool goes_on = false);
    /// Nothing of the old world counts any more.
    void world_opened();
    void scene_leaving();
    void peer_left(rep::PeerId);
    void peer_silent(rep::PeerId, bool);

    // ---- from the hooks. Without a session, and while this machine is not in the world, the game goes on as always
    Answer asks(const Made& made) { return mouth_.asks(made); }
    void follows(u32 follow, Voice voice) { mouth_.follows(follow, voice); }
    void for_others(const Made& made) { mouth_.for_others(made); }
    void stopped(Voice voice) { mouth_.stopped(voice); }
    void turned(Voice voice, Dial d, float value) { mouth_.turned(voice, d, value); }
    bool clashes(Object thing, Object other, Vec3 at) { return mouth_.clashes(thing, other, at); }
    /// Host: is anybody near enough to hear an enemy who stands there?
    bool in_earshot(Vec3 at);
    /// Host: an enemy goes for this player. For the music on his machine.
    void goes_for(rep::PeerId);

    // ---- sound.hpp
    void play(const Event&, Vec3 where);
    void play(const Event&, rep::EntityId from, int part);
    void cry(rep::EntityId from, int part, Vec3 where, bool dying);

    // ---- frame. `now`: this machine's own clock
    void event(rep::EventKind kind, Bytes bytes, rep::PeerId from, double time) { ears_.event(kind, bytes, from, time); }
    void update(double now);
    void late(double now, bool network_tick);

    const Counts& counts() const { return counts_; }
    void numbers(std::string& line) const;

private:
    void forget_everything();

    Port& port_;
    Counts counts_;
    Diary diary_;
    Memory memory_;
    Mouth mouth_;
    Ears ears_;
};

}  // namespace coop::sound
