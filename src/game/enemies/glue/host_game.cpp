// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong.Content.Definitions/ItemDef.hpp"
#include "gen/Footlong/AIManager.hpp"
#include "gen/Footlong/AIManager_Team.hpp"
#include "gen/Footlong/Items.hpp"
#include "gen/Footlong/Sosig.hpp"
#include "gen/Footlong/SosigBehaviorGuard.hpp"
#include "gen/Footlong/SosigBody.hpp"
#include "gen/Footlong/SosigBrain.hpp"
#include "gen/Footlong/SosigLink.hpp"
#include "gen/Footlong/SosigLocomotor.hpp"
#include "gen/Footlong/SosigProfile.hpp"
#include "gen/Footlong/SosigStatsProfile.hpp"
#include "gen/Footlong/SosigWearable.hpp"
#include "gen/Footlong/SpawnedItem.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.PhysicsModule/Rigidbody.hpp"

#include "game/enemies/glue/host_game.hpp"

#include <limits>

#include "base/mutation.hpp"
#include "game/bodies/bodies.hpp"
#include "game/content.hpp"
#include "game/enemies/glue/common.hpp"
#include "game/enemies/glue/real.hpp"
#include "game/items/items.hpp"

namespace coop::enemies::glue {

void GameHost::list_enemies(std::vector<Thing>& out) {
    auto* manager = standing<::game::AIManager>();
    if (!manager || !manager->sosigs()) return;
    for (::game::Sosig* s : *manager->sosigs())
        if (il2::alive(s)) out.push_back(s);
}

void GameHost::list_drones(std::vector<Thing>& out) {
    auto* items = standing<::game::Items>();
    if (!items || !items->_spawnedObjects()) return;
    for (const ::game::SpawnedItem& one : *items->_spawnedObjects()) {
        const ::game::ItemDef* definition = one.ItemDef_backing;
        ::game::GameObject* object = one.Instance_backing;
        if (!definition || !il2::alive(object)) continue;
        auto known = kinds_.find(definition);
        if (known == kinds_.end()) {
            Kind k;
            k.definition = one.ItemDef_backing;
            k.drone = kind_of_drone(object, k.kind);
            k.item = content::index_of(definition);
            known = kinds_.emplace(definition, std::move(k)).first;
        }
        if (known->second.drone && known->second.item != content::kNone) out.push_back(object);
    }
}

std::unique_ptr<RealEnemy> GameHost::enemy(Thing t) {
    auto* sosig = as<::game::Sosig>(t);
    if (!il2::alive(sosig) || !il2::alive(sosig->body().get()) || !sosig->body()->links()) return nullptr;
    const auto seed = seeds_.find(sosig->GetInstanceID());
    return std::make_unique<Real>(sosig, seed == seeds_.end() ? 0 : seed->second);
}

std::unique_ptr<RealDrone> GameHost::drone(Thing t) {
    auto* object = as<::game::GameObject>(t);
    DroneKind kind{};
    if (!core_ || !il2::alive(object) || !kind_of_drone(object, kind)) return nullptr;
    // A hauler lets go of its body in its first frame. Before that it would be looked for in the wrong place.
    if (!body_of_drone(object) || (kind == DroneKind::Hauler && il2::fast::parent(body_of_drone(object)->get_transform()))) return nullptr;
    for (const ::game::SpawnedItem& one : *standing<::game::Items>()->_spawnedObjects()) {
        if (one.Instance_backing != object) continue;
        for (::game::Rigidbody* part : *il2::get_components<::game::Rigidbody>(body_of_drone(object), il2::kChildren | il2::kInactiveToo))
            parts_[part->get_gameObject()->GetInstanceID()] = t;
        return std::make_unique<RealBot>(object, content::index_of(one.ItemDef_backing), kind, *core_);
    }
    return nullptr;
}

bool GameHost::eyes(rep::PeerId p, Vec3& at) {
    const bodies::RemotePlayer* he = bodies::other(p);
    if (!he || !finite(he->eyes.p)) return false;
    at = he->eyes.p;
    return true;
}

bool GameHost::looks_on(rep::PeerId p) {
    const bodies::RemotePlayer* he = bodies::other(p);
    return he && he->life == bodies::Life::Dead;
}

bool GameHost::own_eyes(Vec3& at) {
    const local::Player& me = local::player();
    if (!me.there || !me.alive || !finite(me.eyes.p)) return false;
    at = me.eyes.p;
    return true;
}

// ---- tools

Thing GameHost::carry_out(const Order& order, Thing about) {
    if (order.what == Order::What::MakeEnemy) return make_enemy(order);
    auto* thing = as<::game::UnityObject>(about);
    if (!il2::alive(thing)) return nullptr;
    if (auto* sosig = il2::try_cast<::game::Sosig>(thing)) {
        sosig->DestroySosig(true, true);
    } else {
        il2::destroy(body_of_drone(as<::game::GameObject>(about)));
        il2::destroy(thing);
    }
    return nullptr;
}

/// SosigSpawnerGun.SpawnSosig with the switches of another player's gun.
::game::Sosig* GameHost::make_enemy(const Order& o) {
    auto* manager = standing<::game::AIManager>();
    auto* profile = content::asset<::game::SosigProfile>(o.profile);
    if (!manager || !il2::alive(profile)) return nullptr;
    ::game::Sosig* s = manager->SpawnSosig(profile, o.at, axis_angle({0, 1, 0}, o.yaw), ::game::AIManager_Team(o.team), number());
    if (!il2::alive(s)) return nullptr;
    if (o.own_stats && il2::alive(s->stats().get())) {
        auto* stats = il2::instantiate(s->stats().get());
        stats->_alacrity() = o.stats[0];
        stats->_brawn() = o.stats[1];
        stats->_perception() = o.stats[2];
        stats->_reflex() = o.stats[3];
        stats->_coordination() = o.stats[4];
        stats->_grit() = o.stats[5];
        stats->_nerve() = o.stats[6];
        s->stats() = stats;
    }
    s->brain()->neutralSecurity() = o.neutral;
    s->brain()->AddBehavior(il2::create_scriptable<::game::SosigBehaviorGuard>());
    if (o.passive) {
        s->brain()->RemoveAllBehaviors();
        s->locomotor()->set_enabled(false);
    }
    if (o.immortal) {
        constexpr float kEver = std::numeric_limits<float>::infinity();
        ::game::SosigBody* body = s->body();
        body->SetMustard(kEver);
        body->concussionThreshold() = body->stunThreshold() = body->staggerThreshold() = kEver;
        for (::game::SosigLink* link : *body->links()) link->startIntegrity() = link->Integrity() = kEver;
    }
    return s;
}

// ---- the items feature

void GameHost::held(Thing item, rep::EntityId by, int hand) {
    auto* object = as<::game::GameObject>(item);
    if (items::held_by_enemy(object, by, hand)) return;
    // Somebody else has it by now.
    if (auto* he = static_cast<Real*>(core_ ? core_->enemy(by) : nullptr)) he->drop(hand, item);
}

void GameHost::carried(Thing item, rep::EntityId by, int link, const Pose& at) { items::on_enemy(as<::game::GameObject>(item), by, link, at); }

void GameHost::let_go(Thing item) {
    // What has been destroyed ends by itself.
    auto* object = as<::game::GameObject>(item);
    if (!il2::alive(object)) return;
    // What a person wears is no thing for anybody else. From now on it is one like any other.
    if (il2::get_component<::game::SosigWearable>(object) && !COOP_MUT("the_piece_stays_on_show")) items::release(object);
    items::let_go(object);
}

void GameHost::give(Thing item, rep::PeerId to, int hand) {
    auto* object = as<::game::GameObject>(item);
    if (il2::get_component<::game::SosigWearable>(object) && !COOP_MUT("the_piece_stays_on_show")) items::release(object);
    items::give(object, to, items::Hand(hand));
}

rep::EntityId GameHost::entity_of(Thing item) {
    auto* object = as<::game::GameObject>(item);
    return il2::alive(object) ? items::entity_of(object) : rep::kNoEntity;
}

bool GameHost::attempt(const char* what, void (*step)(void*), void* context) {
    return guard(singles_, what, [&] { step(context); });
}

// ---- chance

i32 GameHost::seed_for_growths(::game::Sosig* s) { return seeds_[s->GetInstanceID()] = number(); }

Thing GameHost::drone_with_part(i32 instance) const {
    const auto it = parts_.find(instance);
    return it == parts_.end() ? nullptr : it->second;
}

void GameHost::scene_leaving() {
    session_ended();
    seeds_.clear();
}

/// The seeds stay with those who have grown by them: the next session can begin in the same scene.
void GameHost::session_ended() {
    kinds_.clear();
    parts_.clear();
}

}  // namespace coop::enemies::glue
