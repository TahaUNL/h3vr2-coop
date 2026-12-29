// What the decisions of this feature (core.hpp) need from the game, the registry and the other features. The glue does
// it with the game's classes, the tests with a made-up game. No function here decides anything. Everything is in world
// space.
//
// known(), play(), cry(), turn(), stop() and raise_music() may throw when the game does: the core has made its note before it
// calls them, so nothing is tried twice, and goes on with the next sound in the next frame. The others never throw;
// what goes wrong there comes back as the answer that stands for "nothing".
#pragma once

#include <utility>
#include <vector>

#include "game/sound/gate.hpp"
#include "game/sound/messages.hpp"
#include "rep/types.hpp"

namespace coop::sound {

/// An object of the scene, as the glue names it: the Transform that the game gives a sound, or a collider. 0: none.
using Object = u64;

/// A sound that is being played here (Audio.PlayingSound), as long as the core has not said forget(). Never used twice.
/// 0: none.
using Voice = u32;

enum class Life : u8 {
    Sounds,    // or waits, because its place is far away
    Over,      // it has ended by itself or was stopped, or nothing can be found out about it
    Stranded,  // it sounds, but the object that it comes from is asleep or gone: nobody is left who would end it
};

/// Objects of ours that sounds of others come from.
inline constexpr int kSpeakers = 64;

/// What is near a place that the game has given without an object.
struct Nearby {
    bool mine = false;     // an item within reach that is mine or carried by my player
    bool others = false;   // one of somebody else
    float to_hand = 1000;  // metres to the nearer hand of my player
};

/// Somebody one can talk to: every machine has made him by itself, and there he speaks with its own player.
enum class Person : u8 {
    Nobody,  // it is none of them, or he says nothing at this moment
    Speaks,  // on this machine
    Absent,  // my player has not found him, so he does not stand here
};

/// What the game is about to play here. In `sound` the glue fills in everything that the game says; `at` is always
/// there. What it comes from is found out by the core.
struct Made {
    Object object = 0;  // the Transform in its parameters; 0: it has only a place
    Sound sound;
};

class Port {
public:
    virtual ~Port() = default;

    // ---- the registry
    virtual rep::PeerId self() const = 0;
    virtual double host_time() const = 0;
    /// Which moment of him is shown now; 0: none yet.
    virtual double playback(rep::PeerId) const = 0;
    /// He is in this world and hears events. Of my own number: this machine is.
    virtual bool in_world(rep::PeerId) const = 0;
    /// kNoPeer: there is no such entity, or not any more.
    virtual rep::PeerId owner(rep::EntityId) const = 0;
    /// It is a player himself, and not something that he has or an enemy who is his machine's.
    virtual bool is_player(rep::EntityId) const = 0;
    virtual bool send(rep::EventKind, Bytes, rep::Audience, rep::Delivery) = 0;

    // ---- what the game's sounds come from
    virtual Source what_is(Object) = 0;
    virtual Nearby around(Vec3 at, float reach) = 0;

    // ---- where things are
    /// The head of a player, mine included. False: he has none here.
    virtual bool ears(rep::PeerId, Vec3& out) = 0;
    /// Where a thing or a part of it is shown now, and how it is turned. False: it is not shown.
    virtual bool where(rep::EntityId, int part, Pose& out) = 0;
    virtual Person person(rep::EntityId) = 0;
    /// It comes from something that others see and my player does not, because he has not found the merchant: a box for which nobody has paid, or the scanner of that store
    /// (Sound::store).
    virtual bool of_a_shut_store(const Sound&) = 0;

    // ---- playing here, past the gate
    /// This build of the game has it. Asked once for each event.
    virtual bool known(const Event&) = 0;
    /// Audio.PlaySound with new parameters. `speaker`: from this one of our kSpeakers objects, which is put there; -1:
    /// from the place itself. 0: the game has not played it. Which way it looks counts too: what is said or struck away from me is softer.
    virtual Voice play(const Sound&, int speaker, const Pose& at) = 0;
    /// What one of the game's figures says when it is hurt, or when it dies: the event, the line, and whether it is urgent. Every time another
    /// line. False: this build has none.
    virtual bool cry(bool dying, Sound& out) = 0;
    /// Moves and turns a speaker.
    virtual void put(int speaker, const Pose& at) = 0;
    /// Of the game's own voices too, like the next three.
    virtual Life life(Voice) = 0;
    /// Also one that has not begun yet because its place is far away: then its parameters are changed.
    virtual void turn(Voice, Dial, float value) = 0;
    virtual void stop(Voice) = 0;
    virtual void forget(Voice) = 0;
    /// Sounds that the game keeps hold of (Row::held) and that go on already: they have begun before anybody listened. Not
    /// those that have a voice. Each belongs to the core from now on, until forget().
    virtual void running(const Table&, std::vector<std::pair<Made, Voice>>& out) = 0;

    /// An enemy goes for my player: MusicController.AddEnvelope with the game's own numbers.
    virtual void raise_music() = 0;
    /// Whoever speaks here with my player breaks off.
    virtual void hush(rep::EntityId) = 0;
};

/// Stops and forgets all of them. When the game throws at one, that one is forgotten all the same, and the rest waits
/// for the next call.
inline void end_all(Port& port, std::vector<Voice>& voices) {
    struct Forget {
        Port& port;
        Voice voice;
        ~Forget() { port.forget(voice); }
    };
    while (!voices.empty()) {
        const Forget last{port, voices.back()};
        voices.pop_back();
        port.stop(last.voice);
    }
}

}  // namespace coop::sound
