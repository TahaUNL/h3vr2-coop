// By how much the height that the game has of my player is too low. The game takes it in the moment in which he presses a button for it, at
// every start and at a terminal, and he looks down at that button: his eyes are 3 to 8 cm lower then than while he looks ahead. So far above
// the ground his feet would hang for the rest of the evening.
#pragma once

#include "base/mutation.hpp"
#include "game/puppet/figure.hpp"

namespace coop::puppet {

class Measured {
public:
    /// Once per frame. `set`: his height, as the settings of the game have it. `head`: in his room, from where the game takes it. `rig`: another
    /// number means another scene, whose settings have to be read from the save first. Returns how much lower his eyes were when `set` was
    /// taken, and 0 when nobody has seen that.
    float follow(float set, const Pose& head, u32 rig) {
        constexpr float kSinceThen = 0.03f;  // metres that his head goes until the end of that frame, at most
        const bool changes = rig == rig_ && set != set_ && !is_taken(set);
        set_ = set, rig_ = rig;
        // It changes too when a save is read. Then it has nothing to do with where his head is.
        if (changes && finite(head) && (std::fabs(head.p.y - set) < kSinceThen || COOP_MUT("every_height_is_taken_now"))) taken_ = set, nodded_ = nodded(normalized(head.q));
        return is_taken(set) && !COOP_MUT("he_looked_ahead") ? nodded_ : 0;
    }

private:
    /// Also as the next scene has it out of the save.
    bool is_taken(float set) const { return std::fabs(set - taken_) < 0.0005f; }

    float set_ = 0;     // in the last frame
    u32 rig_ = 0;
    float taken_ = 0, nodded_ = 0;
};

}  // namespace coop::puppet
