// Where the game tells the core what it is about to play, and what becomes of it.
#pragma once

#include "game/sound/core.hpp"
#include "game/sound/glue/game_port.hpp"
#include "il2/guard.hpp"

namespace game {
struct AIManager_SpeechChannel;
struct IPlayingSound;
struct SosigBrain;
}  // namespace game

namespace coop::sound::glue {

class Hooks {
public:
    Hooks(Core& core, GamePort& port, Feature& feature) : core_(core), port_(port), feature_(feature) {}
    /// Once. Without a session every callback lets the game do what it wants.
    void install();

private:
    void install_sounds();
    void install_callers();
    void install_enemies();
    void give_back_voice();

    Core& core_;
    GamePort& port_;
    Feature& feature_;
    u32 follow_ = 0;  // the answer of the gate to the sound that the game begins right now
    // Who cries out right now although he is speaking, and what he is saying: only for the others.
    il2::Handle<::game::SosigBrain> kept_;
    il2::Handle<::game::IPlayingSound> voice_;
    il2::Handle<::game::AIManager_SpeechChannel> channel_;
};

}  // namespace coop::sound::glue
