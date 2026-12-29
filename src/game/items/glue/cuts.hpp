// A blade in somebody: for the game that is a joint between the two, and what the link remembers of how deep it was. Both can begin and end without anybody being told: when a
// thing changes hands nobody is stabbed and nobody is healed.
#pragma once

#include "game/items/glue/things.hpp"
#include "game/items/port.hpp"
#include "il2/guard.hpp"

namespace game {
struct MeleeBlade;
struct MeleeBlade_Cut;
struct SosigLink;
}  // namespace game

namespace coop::items {

class Anatomies;

/// Once: what makes a cut silent.
void hook_cuts(Feature&);

/// Port::stuck_in(). `group`: of the thing.
bool stuck_in(Things&, Anatomies&, const std::vector<Body*>& group, Port::Cut& out);
/// Port::adopt() and Port::hand_over(). Both bodies of the physics are awake.
bool adopt(Things&, Anatomies&, const Port::Cut&);
void hand_over(Anatomies&, const std::vector<Body*>& from, const std::vector<Body*>& to);
/// Whether an enemy is cut, or a picture of one.
bool in_an_enemy(::game::MeleeBlade_Cut*);
/// It is over, and nobody is told. It has cost him what it has cost him.
void end_quietly(::game::MeleeBlade*, ::game::MeleeBlade_Cut*);

}  // namespace coop::items
