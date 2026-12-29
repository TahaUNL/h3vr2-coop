// When a scene begins and ends for the features, seen from the one thing that tells it for sure: which
// object Player.I is. The rig is part of every scene, so another one means another scene, whatever way led
// there (transition, death, start screen).
#pragma once

#include "base/types.hpp"

namespace coop::mod {

class SceneWatch {
public:
    enum class Change : u8 { None, Leaving, Ready };

    /// Every frame, again until it says None. `player`: a number for the player object that lives now, 0 for
    /// none. The same number never stands for two objects one after the other. `may_begin`: false in the middle
    /// of a frame, where only the end of the old scene counts; the new one begins with the next frame.
    Change look(u64 player, bool may_begin) {
        if (player == current_) return Change::None;
        if (current_ != 0) {
            current_ = 0;
            return Change::Leaving;
        }
        if (!may_begin) return Change::None;
        current_ = player;
        return Change::Ready;
    }

private:
    u64 current_ = 0;
};

}  // namespace coop::mod
