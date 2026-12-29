// A level that is made for more than one player (run/size.hpp): more rooms and halls, on every machine alike, and more to find, which
// the host puts there. Everything is asked for in a call or two of the generator, and nothing of it stays with the game.
#pragma once

#include "base/types.hpp"
#include "il2/guard.hpp"

namespace coop::scene {
class Core;
}

namespace coop::run::glue {

void install_larger_levels(Feature& feature);

/// What has come of a level. On the host a line in the log: it says what a larger level costs.
class Report {
public:
    void new_scene(double now);
    /// The level has one of the plans that grow. (There are others in free play.)
    void plan_grows() { grows_ = true; }
    bool grows() const { return grows_; }
    /// The loot is about to be put out: money for all rooms, and places that can hold so many things.
    void loot(int money, int places, int things) { money_ = money, places_ = places, things_ = things; }
    /// Once per frame. Told is it on the host only, when he sees the level for the first time.
    void update(const scene::Core& core, bool built, bool host, double now);

private:
    bool grows_ = false;
    bool told_ = false;
    double begins_ = 0;       // the scene
    double sees_ = 0;         // when he has seen something last
    double built_after_ = -1;
    int money_ = 0, places_ = 0, things_ = 0;
};

}  // namespace coop::run::glue
