// The game's Audio in the words of the core: what it is about to play, playing something past the gate, and the sounds
// that somebody keeps hold of. Calls the game, so most of it can throw.
#pragma once

#include <array>
#include <vector>

#include "game/sound/mouth.hpp"
#include "il2/runtime.hpp"

namespace game {
struct Audio_PlayingSound;
struct EventInstance;
struct EventReference;
struct GameObject;
struct IPlayingSound;
struct SoundParams;
struct Transform;
}  // namespace game

namespace coop::sound::glue {

inline Object number_of(const ::game::Transform* t) { return reinterpret_cast<Object>(t); }
inline ::game::Transform* transform_of(Object o) { return reinterpret_cast<::game::Transform*>(o); }

Event event_of(const ::game::EventReference&);
/// The game has one class for this interface.
::game::Audio_PlayingSound* one_of(::game::IPlayingSound*);
/// What stands in the parameters of Audio.PlaySound.
Made read(const ::game::EventReference&, ::game::SoundParams*);
/// -1: a name that the core does not know.
int dial_of(const il2::String* name);

class Voices {
public:
    Voices() = default;
    Voices(const Voices&) = delete;
    Voices& operator=(const Voices&) = delete;

    /// Keeps hold of a sound that the game has begun. 0 for null.
    Voice keep(::game::IPlayingSound*);
    /// As in port.hpp.
    void running(const Table&, std::vector<std::pair<Made, Voice>>& out);
    /// 0: nobody keeps hold of it.
    Voice find(const ::game::Audio_PlayingSound*) const;
    /// By the handle of FMOD inside of it.
    Voice find(const ::game::EventInstance*) const;

    // ---- as in port.hpp
    bool known(const Event&);
    Voice play(const Sound&, int speaker, const Pose& at);
    /// The foot of somebody who is only a picture here. Nobody will ask about it again, and nobody is told: so the pitch can be lower than
    /// what goes over the wire.
    void step(const Event&, Vec3 at, float intensity, float pitch);
    void put(int speaker, const Pose& at);
    Life life(Voice) const;
    void turn(Voice, Dial, float value);
    void stop(Voice);
    void forget(Voice);

    /// The objects of ours go with the scene. What is kept is not touched.
    void scene_gone();
    size_t kept() const { return kept_.size(); }

private:
    struct Kept {
        Voice voice;
        il2::Handle<::game::Audio_PlayingSound> sound;
        il2::Handle<::game::GameObject> object;  // that it comes from; none: it has only a place, or it is a speaker of ours
    };
    Voice add(::game::Audio_PlayingSound*, ::game::GameObject* object);
    const Kept* at(Voice) const;
    ::game::IPlayingSound* begin(const Sound&, ::game::Transform* from, Vec3 at);
    ::game::Transform* speaker(int);

    std::vector<Kept> kept_;
    Voice last_ = 0;
    std::array<il2::Handle<::game::Transform>, size_t(kSpeakers)> speakers_;
};

}  // namespace coop::sound::glue
