// What the core of this feature needs, done with the game's classes, the registry and the other features.
#pragma once

#include <optional>

#include "game/sound/glue/voices.hpp"
#include "il2/guard.hpp"

namespace game {
struct SosigBrain;
}  // namespace game

namespace coop::sound::glue {

/// In place of an object: the one whose function of the game runs right now, GamePort::caller.
inline constexpr Object kCaller = 1;

/// As SosigBrain.Speak asks for it.
bool speaks(::game::SosigBrain*);

class GamePort final : public Port {
public:
    /// Errors of questions that must not throw are booked there.
    explicit GamePort(Feature& feature) : feature_(feature) {}

    rep::PeerId self() const override;
    double host_time() const override;
    double playback(rep::PeerId) const override;
    bool in_world(rep::PeerId) const override;
    rep::PeerId owner(rep::EntityId) const override;
    bool is_player(rep::EntityId) const override;
    bool send(rep::EventKind, Bytes, rep::Audience, rep::Delivery) override;

    Source what_is(Object) override;
    Nearby around(Vec3 at, float reach) override;
    bool ears(rep::PeerId, Vec3& out) override;
    Person person(rep::EntityId) override;
    bool of_a_shut_store(const Sound&) override;
    bool where(rep::EntityId, int part, Pose& out) override;

    bool known(const Event& e) override { return voices.known(e); }
    Voice play(const Sound& s, int speaker, const Pose& at) override { return voices.play(s, speaker, at); }
    bool cry(bool dying, Sound& out) override;
    void put(int speaker, const Pose& at) override { voices.put(speaker, at); }
    Life life(Voice v) override { return voices.life(v); }
    void turn(Voice v, Dial d, float value) override { voices.turn(v, d, value); }
    void stop(Voice v) override { voices.stop(v); }
    void forget(Voice v) override { voices.forget(v); }
    void running(const Table&, std::vector<std::pair<Made, Voice>>& out) override;
    void raise_music() override;
    void hush(rep::EntityId) override;

    Voices voices;
    /// Whose sound it is when the game gives it only a place. Hooks around the functions that do that say it.
    std::optional<Source> caller;
    /// Somebody one can talk to is just being made to cry out.
    bool cries = false;
    /// What somebody is just about to say ends what he is saying (SosigVoiceLine.highPriority).
    bool urgent = false;

    /// A thing that has left its store is just flying home: the cloud in which it goes is not known to anybody, and is of this thing.
    std::optional<Source> flies_home;

private:
    Feature& feature_;
};

}  // namespace coop::sound::glue
