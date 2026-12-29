// The guards. Everything with which the game changes a sosig ends in one of a few functions (maps/03, 3.2; maps/02, 6.8).
// For a puppet none of them happens, on no machine, whatever brings them about; what my own player's weapons bring about is
// written down for whoever decides. A real sosig passes after one look into a table.
#include "gen/Footlong.Damage/DamageSummary.hpp"
#include "gen/Footlong/AIManager.hpp"
#include "gen/Footlong/BluntHitSummary.hpp"
#include "gen/Footlong/DamageCalculator_SosigDamage.hpp"
#include "gen/Footlong/DifficultyManager.hpp"
#include "gen/Footlong/DifficultyManager_Damage.hpp"
#include "gen/Footlong/DifficultyManager_Difficulty.layout.hpp"
#include "gen/Footlong/HandCollider.hpp"
#include "gen/Footlong/HitSummary.hpp"
#include "gen/Footlong/ISosigStatProvider.hpp"
#include "gen/Footlong/MeleeBlade.hpp"
#include "gen/Footlong/MeleeBlade_Cut.hpp"
#include "gen/Footlong/MeleeWeapon.hpp"
#include "gen/Footlong/NaniteCube.hpp"
#include "gen/Footlong/Sosig.hpp"
#include "gen/Footlong/SosigBody.hpp"
#include "gen/Footlong/SosigBrain.hpp"
#include "gen/Footlong/SosigDamageRenderer.hpp"
#include "gen/Footlong/SosigHands.hpp"
#include "gen/Footlong/SosigLink.hpp"
#include "gen/Footlong/SosigStatEffects.hpp"
#include "gen/Footlong/SosigStatEffects_EffectCurve.hpp"
#include "gen/Footlong/SosigWearable.hpp"
#include "gen/Footlong/VirtualRigidbody.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.PhysicsModule/Collider.hpp"
#include "gen/UnityEngine.PhysicsModule/Rigidbody.hpp"

#include "game/puppet/glue/common.hpp"

#include "game/puppet/glue/access.hpp"

#include "base/mutation.hpp"
#include "game/puppet/blunt.hpp"
#include "mod/module.hpp"

namespace coop::puppet::glue {

namespace {

using il2::Flow;
using il2::Hook;
using Part = Crowd::Part;

// ---- the stroke that is open

u32 g_open = 0;  // number of the puppet; 0: none

void open(const Part& p, Recorder::Stroke stroke) {
    stroke.link = p.link;
    g_crowd.hits.begin(p.number, stroke);
    g_open = p.number;
    Puppet::Impl::of(*p.puppet).struck = true;
}

void close() {
    if (g_open == 0) return;
    g_open = 0;
    g_crowd.hits.end();
}

/// Of the link whose stroke it is.
Pose place_of(const Part& p) { return il2::fast::pose(p.puppet->link_transform(p.link)); }

/// How the weapon goes past the link here, in the space of the link.
Vec3 way_of(const Part& p, Vec3 weapon, Vec3 at) {
    const Pose here = place_of(p);
    const Motion link = Puppet::Impl::of(*p.puppet).motion_of(p.link);
    return inverse(here.q) * (weapon - link.velocity - cross(link.spin, at - here.p));
}

/// How heavy the link is for what strikes it; 0: it gives way by itself, like that of every sosig.
float held_mass(const Part& p) {
    const Puppet::Impl& body = Puppet::Impl::of(*p.puppet);
    if (body.clone.fallen() || body.own_feet() || COOP_MUT("struck_like_a_wall")) return 0;
    std::array<bool, kLinks> gone{}, cut{};
    for (int i = 0; i < kLinks; i++) gone[size_t(i)] = p.puppet->exploded(i), cut[size_t(i)] = p.puppet->severed(i);
    return struck_mass(p.link, gone, cut);
}

/// Somebody whom his own game moves. What is only a movement of his happens to him here.
bool on_own_feet(const void* self) {
    const Part p = g_crowd.find(self);
    return p && Puppet::Impl::of(*p.puppet).own_feet();
}

/// By how much SosigBody.TookDamage makes the damage of a link smaller or bigger, by the setting of the player.
float share_of_damage() {
    using Damage = ::game::DifficultyManager_Damage;
    auto* setting = standing<::game::DifficultyManager>();
    const Damage how = setting ? setting->GetCurrentDifficulty().enemyDamage : Damage::Normal;
    return COOP_MUT("he_flinches_alike") ? 1 : how == Damage::Reduced ? 0.35f : how == Damage::Full ? 1.5f : 1;
}

/// He feels it at once: what SosigBody.TookDamage does at its end, for the machine of whoever has struck him.
void feels(::game::SosigBody* body, const ::game::DamageCalculator_SosigDamage& d, int link) {
    const Part p = g_crowd.find(body);
    if (!p || !Puppet::Impl::of(*p.puppet).own_feet() || link < 0 || link >= kLinks) return;
    guard(g_effects, "somebody flinches", [&] {
        auto* manager = standing<::game::AIManager>();
        ::game::SosigStatEffects* effects = manager ? manager->get_StatEffects() : nullptr;
        if (!il2::alive(effects) || !effects->painSensitivity()) return;
        const float pain = effects->painSensitivity()->Get(static_cast<::game::ISosigStatProvider*>(static_cast<void*>(body->sosig().get())));
        p.puppet->flinch((d.integrityDamage * share_of_damage() + (body->hasMustard() ? d.mustardLossInstant : 0)) * pain * 0.2f, link);
    });
}

/// In the hand of an enemy. It strikes players by a way of its own (docs/COMBAT.md, 7), and nobody else.
bool of_an_enemy(::game::MeleeWeapon* weapon) {
    ::game::Sosig* holder = nullptr;
    return il2::alive(weapon) && weapon->IsBeingUsedBySosig(holder) && !COOP_MUT("enemies_strike_for_me");
}

// ---- what the leaves say

Hit with_numbers(const Part& p, Leaf leaf, float amount, const ::game::DamageSummary* damage) {
    Hit h;
    h.leaf = leaf;
    h.link = p.link;
    h.amount = amount;
    if (!damage) return h;
    // Of the whole body: the recorder knows which link it is about, but the space is needed here.
    const int link = p.link >= 0 ? p.link : g_crowd.hits.open_link();
    const Pose here = il2::fast::pose(p.puppet->link_transform(link));
    const Quat in = inverse(here.q);
    h.at = in * (damage->position - here.p);
    h.normal = in * damage->normal;
    h.direction = in * damage->direction;
    return h;
}

/// True: it is a puppet, and what was about to happen does not. `note` is asked only when my player has done it.
template <class Note>
bool stopped(const void* self, Note&& note) {
    const Part p = g_crowd.find(self);
    if (!p || Allowed::now()) return false;
    if (g_open == p.number) g_crowd.hits.add(p.number, note(p));
    return true;
}

/// For what leaves no trace: my player's weapons do not do it by themselves.
bool stopped(const void* self) { return g_crowd.find(self) && !Allowed::now(); }

const ::game::DamageSummary* of(const il2::Nullable<::game::DamageSummary>& d) { return d.has ? &d.value : nullptr; }

// ---- hooks

void guard_strokes(Feature& f) {
    using Bullet = Hook<::game::SosigLink::M::TakeHitDamage>;
    Bullet::before(f, [](::game::SosigLink* self, ::game::HitSummary& hit, bool&, float&, float&, bool&, bool&, bool&, bool&, bool&, bool&) {
        if (const Part p = g_crowd.find(self)) open(p, {.blow = Blow::Bullet, .way = inverse(place_of(p).q) * hit.AverageVelocity});
    });
    Bullet::after(f, [](::game::SosigLink*, ::game::HitSummary&, bool&, float&, float&, bool&, bool&, bool&, bool&, bool&, bool&) { close(); });

    using Blunt = Hook<::game::SosigLink::M::BluntHit>;
    Blunt::before(f, [](::game::SosigLink* self, ::game::BluntHitSummary& blow, Flow<void>& flow) {
        const Part p = g_crowd.find(self);
        if (!p) return;
        // What is worn is a body of its own on the game's sosigs, and a club that meets it hurts nobody.
        ::game::Collider* met = blow.hitCollider;
        // Somebody lent is one of them, and for him the game has seen to it.
        if (il2::alive(met) && !p.puppet->lent() && !g_crowd.find(met) && !COOP_MUT("a_helmet_is_a_head")) return flow.skip();
        ::game::Component* weapon = blow.rigidbody.get();
        auto* melee = il2::alive(blow.rigidbody.get()) ? il2::get_component<::game::MeleeWeapon>(blow.rigidbody) : nullptr;
        if (!melee && il2::alive(blow.collider.get())) melee = il2::get_component_in_parent<::game::MeleeWeapon>(blow.collider);
        if (of_an_enemy(melee)) return flow.skip();
        if (melee) weapon = melee;
        else if (il2::alive(blow.rigidbody.get()))
            if (auto* fist = il2::get_component<::game::HandCollider>(blow.rigidbody)) weapon = fist;

        if (const float struck = held_mass(p); struck > 0 && il2::alive(blow.rigidbody.get())) {
            const float heavy = blow.rigidbody->get_mass(), measured = blow.strength;
            blow.strength = strength_of_blow(measured, length(blow.impulse), heavy, kLinkMass[size_t(p.link)], struck);
            COOP_INFO("puppet: %.1f kg strike link %d with %.1f, and with %.1f if it gave way", double(heavy), p.link, double(measured), double(blow.strength));
            if (!(blow.strength > 0)) return flow.skip();
        }
        // The game gives the way of the link as seen from the weapon.
        open(p, {.blow = Blow::Blunt, .weapon = weapon, .strength = blow.strength, .way = inverse(place_of(p).q) * -blow.relativeVelocity});
    });
    Blunt::after(f, [](::game::SosigLink*, ::game::BluntHitSummary&, bool) { close(); });

    const auto blade = [&f](auto hook, Blow which) {
        using Cuts = decltype(hook);
        Cuts::before(f, [which](::game::SosigLink* self, ::game::MeleeBlade_Cut*& cut) {
            const Part p = g_crowd.find(self);
            if (!p) return;
            ::game::MeleeBlade* edge = cut ? cut->blade().get() : nullptr;
            ::game::MeleeWeapon* weapon = il2::alive(edge) ? edge->weapon().get() : nullptr;
            if (!il2::alive(weapon) || of_an_enemy(weapon)) return;
            const Vec3 at = cut->GetCutCenter();
            ::game::Rigidbody* body = weapon->get_Rigidbody();
            const Vec3 way = way_of(p, il2::alive(body) ? body->GetPointVelocity(at) : Vec3{}, at);
            Vec3 wound;
            if (which == Blow::BladeOut && il2::alive(cut->cuttingBody().get())) wound = inverse(place_of(p)).point(cut->get_WorldBodyCutPoint());
            open(p, {.blow = which, .weapon = weapon, .strength = length(way), .way = way, .blade = edge, .wound = wound});
        });
        Cuts::after(f, [](::game::SosigLink*, ::game::MeleeBlade_Cut*&, bool) { close(); });
    };
    blade(Hook<::game::SosigLink::M::StartCut>{}, Blow::BladeIn);
    blade(Hook<::game::SosigLink::M::UpdateCut>{}, Blow::BladeCuts);
    blade(Hook<::game::SosigLink::M::EndCut>{}, Blow::BladeOut);

    Hook<::game::MeleeBlade::M::TryStartCut>::before(f, [](::game::MeleeBlade* self, ::game::Collider*& met, Vec3&, Vec3&, Vec3& force, Vec3&, Flow<void>& flow) {
        if (g_crowd.size() == 0) return;
        Part p = g_crowd.find(met);
        if (!p) {
            int link = 0;
            const Puppet* worn_by = Puppet::of(met, &link);
            if (!worn_by || worn_by->lent() || il2::get_component_in_parent<::game::NaniteCube>(met)) return;
            // The game looks for the body above what the blade has met. A pack is a body of its own on its sosigs, and the blade goes through that into the link behind it. In a picture it
            // hangs on the link, and so the blade is in that one. Another player is not cut through what he wears.
            if (worn_by->spec().role == Role::Player || link < 0 || COOP_MUT("his_pack_stops_a_blade")) return flow.skip();
            p = g_crowd.find(worn_by->link(link));
            if (!p) return flow.skip();
        }
        const float struck = held_mass(p);
        ::game::MeleeWeapon* weapon = self->weapon();
        ::game::Rigidbody* body = il2::alive(weapon) ? weapon->get_Rigidbody() : nullptr;
        if (struck > 0 && il2::alive(body)) force = force * push_share(body->get_mass(), struck);
    });
}

void guard_leaves(Feature& f) {
    using Damage = ::game::DamageSummary;
    using MaybeDamage = il2::Nullable<Damage>;
    Hook<::game::SosigLink::M::DamageIntegrity>::before(f, [](::game::SosigLink* self, float& amount, Damage& damage, bool&, Flow<void>& flow) {
        if (stopped(self, [&](const Part& p) { return with_numbers(p, Leaf::DamageIntegrity, amount, &damage); }) && !COOP_MUT("pictures_break")) flow.skip();
    });
    Hook<::game::SosigBody::M::DepleteMustard>::before(f, [](::game::SosigBody* self, float& amount, MaybeDamage& damage, Flow<void>& flow) {
        if (stopped(self, [&](const Part& p) { return with_numbers(p, Leaf::DepleteMustard, amount, of(damage)); })) flow.skip();
    });
    Hook<::game::SosigBody::M::AddBleeding_Single_Nullable_DamageSummary>::before(
        f, [](::game::SosigBody* self, float& amount, MaybeDamage& damage, Flow<void>& flow) {
            if (stopped(self, [&](const Part& p) { return with_numbers(p, Leaf::AddBleeding, amount, of(damage)); })) flow.skip();
        });
    // A blade that comes out: the normal is its way.
    Hook<::game::SosigBody::M::AddBleeding_Single_Vector3_Vector3_Transform>::before(
        f, [](::game::SosigBody* self, float& amount, Vec3& at, Vec3& normal, ::game::Transform*&, Flow<void>& flow) {
            Damage damage{};
            damage.position = at;
            damage.normal = damage.direction = normal;
            if (stopped(self, [&](const Part& p) { return with_numbers(p, Leaf::AddBleeding, amount, &damage); })) flow.skip();
        });
    Hook<::game::SosigLink::M::PartiallySever>::before(f, [](::game::SosigLink* self, float& amount, ::game::DamageSource&, Flow<void>& flow) {
        if (stopped(self, [&](const Part& p) { return with_numbers(p, Leaf::PartiallySever, amount, nullptr); })) flow.skip();
    });
    Hook<::game::SosigBody::M::TookDamage>::before(f, [](::game::SosigBody* self, ::game::DamageCalculator_SosigDamage& d, i32& link, Flow<void>& flow) {
        if (stopped(self, [&](Part p) {
                p.link = link;
                Hit h = with_numbers(p, Leaf::TookDamage, d.summary.amount, &d.summary);
                h.integrity = d.integrityDamage;
                h.stagger = d.staggerDamage;
                h.mustard = d.mustardLossInstant;
                h.bleeding = d.mustardBleed;
                h.trauma = d.headTrauma;
                h.impact = d.impactStrengthNormalized;
                h.penetrated = d.penetratedShell;
                h.exit_wound = d.exitWound;
                return h;
            })) {
            flow.skip();
            feels(self, d, link);
        }
    });

    // Paint is written down and happens as well: he who has struck sees it at once.
    const auto painted = [](const void* skin, Vec3 at, float radius, Vec3 to, float to_radius, bool line, float damage, float deform) {
        const Part p = g_crowd.find(skin);
        if (!p || g_open != p.number || Allowed::now()) return;
        const Pose here = il2::fast::pose(p.puppet->link_transform(g_crowd.hits.open_link()));
        Hit h;
        h.leaf = Leaf::Paint;
        h.link = -1;
        h.mark = {.line = line, .at = inverse(here).point(at), .to = line ? inverse(here).point(to) : Vec3{}, .radius = radius, .to_radius = to_radius,
                  .damage = damage, .deform = deform};
        g_crowd.hits.add(p.number, h);
    };
    Hook<::game::SosigDamageRenderer::M::AddDamage>::before(
        f, [painted](::game::SosigDamageRenderer* self, Vec3& at, float& radius, float& damage, float& deform, float&) {
            painted(self, at, radius, {}, 0, false, damage, deform);
        });
    Hook<::game::SosigDamageRenderer::M::AddDamageLine>::before(
        f, [painted](::game::SosigDamageRenderer* self, Vec3& at, float& radius, Vec3& to, float& to_radius, float& damage, float& deform, float&) {
            painted(self, at, radius, to, to_radius, true, damage, deform);
        });
}

void guard_the_rest(Feature& f) {
    // Blasts, and what follows from the leaves.
    Hook<::game::SosigBody::M::PainShudder>::before(f, [](::game::SosigBody* self, float&, il2::Nullable<i32>&, Flow<void>& flow) {
        if (stopped(self) && !on_own_feet(self)) flow.skip();
    });
    Hook<::game::SosigBody::M::Concuss>::before(f, [](::game::SosigBody* self, float&, Flow<void>& flow) {
        if (stopped(self)) flow.skip();
    });
    Hook<::game::SosigBody::M::GoBallistic>::before(f, [](::game::SosigBody* self, float&, Flow<void>& flow) {
        if (stopped(self)) flow.skip();
    });
    Hook<::game::SosigHands::M::WorsenAim>::before(f, [](::game::SosigHands* self, float&, Flow<void>& flow) {
        if (stopped(self)) flow.skip();
    });
    // The last net: with all leaves closed nothing gets here.
    using Damage = ::game::DamageSummary;
    Hook<::game::SosigBody::M::Die>::before(f, [](::game::SosigBody* self, Damage&, Flow<void>& flow) {
        if (stopped(self)) flow.skip();
    });
    Hook<::game::SosigBody::M::ExplodeLink>::before(f, [](::game::SosigBody* self, ::game::SosigLink*&, Damage&, Flow<void>& flow) {
        if (stopped(self)) flow.skip();
    });
    Hook<::game::SosigBody::M::SeverLink>::before(f, [](::game::SosigBody* self, ::game::SosigLink*&, Damage&, Flow<void>& flow) {
        if (stopped(self)) flow.skip();
    });
    // Pits and the gun that removes enemies. Of the host's own what he wears is destroyed right here, and no list knows of it afterwards.
    Hook<::game::Sosig::M::DestroySosig>::before(f, [](::game::Sosig* self, bool&, bool& worn_too, Flow<void>& flow) {
        if (stopped(self)) return flow.skip();
        ::game::SosigBody* body = mod::app::role() == mod::app::Role::None || !worn_too ? nullptr : self->body().get();
        auto* worn = il2::alive(body) ? body->wearing().get() : nullptr;
        for (i32 i = 0; worn && i < worn->size(); i++)
            if (il2::alive((*worn)[i])) let_go_of_blades((*worn)[i]);
    });
    // Of the host's own: by a button, by a pit, or because he has lain there long enough.
    Hook<::game::Sosig::M::OnDestroy>::before(f, [](::game::Sosig* self) {
        ::game::SosigBody* body = mod::app::role() == mod::app::Role::None ? nullptr : self->body().get();
        auto* links = body ? body->links().get() : nullptr;
        for (i32 i = 0; links && i < links->size(); i++)
            if (il2::alive((*links)[i])) let_go_of_blades((*links)[i]);
    });
    // Everything that it could say ends here; what it says is told by the host.
    Hook<::game::SosigBrain::M::Speak_EventReference_String_Channel_Boolean>::before(
        f, [](::game::SosigBrain* self, ::game::EventReference&, il2::String*&, ::game::SosigVoiceLine_Channel&, bool&, Flow<bool>& flow) {
            if (stopped(self)) flow.skip(false);
        });
}

}  // namespace

void install_guards(Feature& f) {
    static bool done = false;
    if (std::exchange(done, true)) return;
    guard_strokes(f);
    guard_leaves(f);
    guard_the_rest(f);
}

}  // namespace coop::puppet::glue
