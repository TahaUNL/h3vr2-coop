// My own player as he is hurt: the four boxes by which the game counts, his body as it is seen, and damage by the game's own functions.
#pragma once

#include <array>
#include <optional>
#include <vector>

#include "game/combat/port.hpp"
#include "gen/Footlong.Ballistics/ProjectileEvent.layout.hpp"
#include "il2/runtime.hpp"

namespace game {
struct Collider;
struct PlayerHitbox;
}  // namespace game

namespace coop::combat::glue {

class Kind;

class Me {
public:
    /// Once per frame: with a new rig come new boxes.
    void look();
    void forget();

    /// The box that this collider is. None: it is not mine.
    std::optional<Box> box_of(i32 collider) const;
    /// Anything of my player: a box, a hand, his body as the others see it, and what he holds or has on him.
    bool has(::game::Collider*) const;
    Shape box(Box) const;
    ::game::Collider* collider(Box) const;
    puppet::Links links() const;
    float height() const;
    /// He lives, and is where he can be hit.
    bool in_play() const;

    /// `gun`: for what knows its own projectile. Null: it has a round.
    Harm hit(Box, const PlayerHit::Bullets&, const Culprit&, Kind* gun);
    /// Bullets that the game has flown here. `events`: as it is to be told of them; they are sorted.
    void hit(Box, std::vector<::game::ProjectileEvent>& events);
    Harm strike(Box, const PlayerHit::Blow&, const Culprit&, std::span<const puppet::Mark>);

private:
    struct Hitbox {
        il2::Handle<::game::PlayerHitbox> hitbox;
        il2::Handle<::game::Collider> collider;
        i32 id = 0;
    };
    /// Throws when it is not there.
    ::game::PlayerHitbox* hitbox(Box) const;

    std::array<Hitbox, kBoxes> boxes_;  // by Box
    u32 rig_ = 0;
};

}  // namespace coop::combat::glue
