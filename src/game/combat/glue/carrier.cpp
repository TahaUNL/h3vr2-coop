// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong.Ballistics/BakeEcsExt.hpp"
#include "gen/Footlong.Ballistics/Ballistics.hpp"
#include "gen/Footlong.Ballistics/Ballistics_ProjectileBuild.hpp"
#include "gen/Footlong.Ballistics/ProjectileEvent.hpp"
#include "gen/Footlong.Ballistics/ProjectileEventType.hpp"
#include "gen/Footlong.Content.Definitions/ProjectileDefinition.hpp"
#include "gen/Footlong/HitSummary.hpp"
#include "gen/Unity.Entities/EntityManager.hpp"
#include "gen/UnityEngine.CoreModule/Allocator.hpp"
#include "il2/il2.hpp"

#include "game/combat/glue/carrier.hpp"

#include <algorithm>

#include "game/combat/combat.hpp"
#include "game/combat/glue/try_to.hpp"

namespace coop::combat::glue {

Carrier::Carrier(::game::ProjectileDefinition* definition, Vec3 velocity, const ::game::DamageSource& source) {
    ::game::Ballistics* world = ::game::Ballistics::Instance();
    if (!world) il2::fail("the game has no world for projectiles in this moment");
    if (!il2::alive(definition)) il2::fail("nobody knows this projectile");
    const Scope never_real(Tag::Ghost);  // should it ever fly, it must not hurt anybody
    ::game::Ballistics_ProjectileBuild build = world->Spawn(::game::BakeEcsExt::Baked(reinterpret_cast<::game::IBakeEcs*>(definition)), velocity);
    entity_ = build.Entity;
    // Outside of every scene: if it is forgotten the game removes it by itself.
    build.WithPosition(Vec3{0, -9000, 0});
    build.WithSource(source);
}

Carrier::~Carrier() {
    try_to("remove a carrier", [&] {
        if (!::game::Ballistics::Instance()) return;
        ::game::EntityManager manager = ::game::Ballistics::get_EM();
        if (manager.Exists(entity_)) manager.DestroyEntity(entity_);
    });
}

std::vector<::game::ProjectileEvent> events_of(std::span<const Contact> contacts, ::game::Entity projectile, i32 collider) {
    std::vector<::game::ProjectileEvent> events;
    events.reserve(contacts.size());
    for (const Contact& c : contacts) {
        ::game::ProjectileEvent& e = events.emplace_back();
        e = {};
        e.Instance = projectile;
        e.Velocity = c.velocity;
        e.VelocityAfterShell = c.after_shell;
        e.VelocityAfter = c.after;
        e.Mass = c.mass;
        e.MassAfterShell = c.mass_after_shell;
        e.MassAfter = c.mass_after;
        e.Hit.m_Point = c.at;
        e.Hit.m_Normal = c.normal;
        e.Hit.m_Collider.m_Data = collider;
        e.Type = ::game::ProjectileEventType(c.type);
        e.Depth = c.depth;
    }
    return events;
}

Contact contact_of(const ::game::ProjectileEvent& e) {
    Contact c;
    c.type = Contact::Type(e.Type);
    c.depth = u8(std::clamp(e.Depth, 0, 255));
    c.velocity = e.Velocity;
    c.after_shell = e.VelocityAfterShell;
    c.after = e.VelocityAfter;
    c.mass = e.Mass;
    c.mass_after_shell = e.MassAfterShell;
    c.mass_after = e.MassAfter;
    c.at = e.Hit.m_Point;
    c.normal = e.Hit.m_Normal;
    return c;
}

::game::HitSummary summary_of(std::vector<::game::ProjectileEvent>& events) {
    return ::game::HitSummary::New({events.data(), i32(events.size()), ::game::Allocator::None});
}

}  // namespace coop::combat::glue
