// What the bullets of this machine look for. The game's scene has one number for it, and every bullet and every barrel reads it anew.
// Alone it is the game's. While there are others, bodies stand on a layer of their own (bodies.hpp), and the bullets look there and
// not for the boxes of my player. What a grenade aims its fragments at follows.
#pragma once

#include "base/types.hpp"
#include "il2/runtime.hpp"

namespace game {
struct BallisticsEventManager;
}

namespace coop::combat::glue {

class Targets {
public:
    /// Once per frame, before anything flies.
    void update();
    /// The number is the game's again.
    void give_back();
    /// The game asks these layers for everything at which a grenade is to aim. What it gets instead.
    i32 aimed_at(i32 layers) const;

private:
    il2::Handle<::game::BallisticsEventManager> scene_;  // whose number was changed; none: nobody's
    i32 its_own_ = 0, ours_ = 0;
};

}  // namespace coop::combat::glue
