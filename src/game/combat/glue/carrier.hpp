// A hit that was found on another machine, given to the game's own code. That code asks the projectile of a hit for its
// settings and its source, so for this moment there has to be one: made here, never seen, gone before anything flies.
#pragma once

#include <span>
#include <vector>

#include "game/combat/messages.hpp"
#include "gen/Footlong.Ballistics/ProjectileEvent.layout.hpp"
#include "gen/Footlong.Damage/DamageSource.layout.hpp"
#include "gen/Footlong/HitSummary.layout.hpp"
#include "gen/Unity.Entities/Entity.layout.hpp"

namespace game {
struct ProjectileDefinition;
}

namespace coop::combat::glue {

/// The number of a projectile, as the core knows it.
constexpr u64 number_of(::game::Entity e) { return u64(u32(e.Version)) << 32 | u32(e.Index); }

class Carrier {
public:
    /// `velocity`: at the muzzle; impacts sound by how much of it is left. Throws when there is no world for projectiles.
    Carrier(::game::ProjectileDefinition*, Vec3 velocity, const ::game::DamageSource&);
    ~Carrier();
    Carrier(const Carrier&) = delete;
    Carrier& operator=(const Carrier&) = delete;

    ::game::Entity entity() const { return entity_; }

private:
    ::game::Entity entity_{};
};

/// The contacts as events of the game. `at` and `normal` in the world; `collider`: the instance id of what was hit.
std::vector<::game::ProjectileEvent> events_of(std::span<const Contact>, ::game::Entity projectile, i32 collider);
Contact contact_of(const ::game::ProjectileEvent&);

/// The game sorts the events in place.
::game::HitSummary summary_of(std::vector<::game::ProjectileEvent>&);

}  // namespace coop::combat::glue
