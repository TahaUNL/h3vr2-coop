// The shutter of the stash in the hub, and the shelf that comes out under it.
#pragma once

#include "game/world/glue/common.hpp"

#include <vector>

namespace game {
struct InVentO;
}  // namespace game

namespace coop::world::glue {

/// Open for everybody as long as anybody stands there, by the game's own measure. What is in the stash stays each player's own: for a friend it stands open and empty here.
/// Nothing is told: every machine knows where the others stand.
class Shutters {
public:
    /// The game has just looked for my player at this one.
    void look(::game::InVentO* stash);
    /// From here on they go by my player alone.
    void give_back();

private:
    struct Shutter {
        il2::Handle<::game::InVentO> stash;
        u32 there = 0;  // a bit for each of the others who holds it open
    };
    std::vector<Shutter> held_;  // those at which one of the others stands
};

}  // namespace coop::world::glue
