// The game has some sounds for the ears of its own player only: his shots, his pain, his birth. They come from nowhere
// and are as loud everywhere as in his own hand. What the others hear when he does it stands in the table (docs/SOUND.md,
// section 4; tools/sounds/others.txt): the sound that the game has for somebody else who does the same, or nothing.
#pragma once

#include "game/sound/table.hpp"

namespace coop::sound {

struct StandIn {
    Event event;           // none: nobody else hears anything of it
    float intensity = -1;  // 0 to 1: its Dial::Intensity, for without one the game plays it at its loudest. Below 0: none
};

/// What the others hear of this. Nearly always the same, also of what the table does not have.
StandIn for_others(const Table&, const Event&);
Event shot_for_others(const Table&, Gun, bool suppressed);

}  // namespace coop::sound
