// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong/AIManager.hpp"
#include "gen/Footlong/SecurityHardware.hpp"
#include "gen/Footlong/Sosig.hpp"
#include "gen/Footlong/Threat.hpp"
#include "gen/Footlong/TurretFloorCeiling.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Time.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"

#include "game/enemies/glue/level_turrets.hpp"

#include <algorithm>

#include "game/enemies/enemies.hpp"
#include "game/enemies/glue/ai_world.hpp"
#include "game/enemies/glue/common.hpp"
#include "game/schema.hpp"
#include "game/world/world.hpp"
#include "il2/fast.hpp"
#include "mod/module.hpp"
#include "rep/replicator.hpp"

namespace coop::enemies::glue {

namespace app = mod::app;

bool LevelTurrets::One::works() const { return failures < 5 && turret.live(); }

void LevelTurrets::world_opened() {
    host_.clear();
    client_.clear();
    for (One& one : all_) one.heard = 0;
}

void LevelTurrets::scene_leaving() {
    aims_.scene_leaving();
    all_.clear();
    found_ = false;
}

/// They are parts of the level, so they are all there when it has its names.
void LevelTurrets::find() {
    if (found_ || !world::ready()) return;
    found_ = true;
    for (::game::TurretFloorCeiling* t : *il2::find_objects<::game::TurretFloorCeiling>(true))
        if (const TurretKey key = world::key_of(t->get_gameObject())) {
            One& one = all_.emplace_back();
            one.key = key;
            one.turret = t;
        }
}

// ---- where it stands: TurretFloorCeiling.Update

namespace {

TurretState state_of(::game::TurretFloorCeiling& t) {
    // Whether it looks for somebody says that it had power and that its alarm was on when its Update came last.
    if (t.searching()) return TurretState::Moves;
    ::game::SecurityHardware* power = t.secHardware();
    if (t._EMPedTimer() > 0 || (il2::alive(power) && !power->get_Powered())) return TurretState::NoPower;
    return t.raised() || t.raiseAnimating() ? TurretState::Moves : TurretState::InItsBox;
}

TurretRest place_of(::game::TurretFloorCeiling& t) { return {t.raised(), t.raiseLerp(), full_circle(t.rotation())}; }

void put(::game::TurretFloorCeiling& t, const TurretRest& at) {
    t.raised() = at.raised;
    t.raiseLerp() = at.lift;
    t.raiseAnimating() = at.lift != (at.raised ? 1.0f : 0.0f);  // it goes on from there when it has power again
    t.rotation() = at.turned;
    if (::game::Transform* top = t.turretTransform(); il2::alive(top)) il2::fast::set_local_pose(top, {t.raisedPosition() * at.lift, axis_angle({0, 1, 0}, at.turned * kDegToRad)});
}

}  // namespace

// ---- host

void LevelTurrets::tell(const Host& host) {
    find();
    if (all_.empty()) return;
    now_.clear();
    for (One& one : all_)
        if (one.works() && !guard(singles_, "read a turret", [&] { now_.push_back({one.key, read(*one.turret.get(), host), world::find(one.key).entity}); })) one.failures++;
    rep::Replicator& registry = app::registry();
    host_.update(now_, [&](TurretKey key, Bytes bytes) {
        const rep::EntityId id = world::entity_for(key);
        return registry.set_stream(id, game::prop_stream::kMoving, bytes, registry.host_time()) ? id : rep::kNoEntity;
    });
}

TurretAim LevelTurrets::read(::game::TurretFloorCeiling& t, const Host& host) const {
    TurretAim aim;
    if (state_of(t) == TurretState::Moves) aim.rest.reset();
    else aim.rest = place_of(t);
    aim.shocked = t._EMPedTimer() > 0;
    aim.chaffed = t._chaffBlindTimer() > 0;
    ::game::Threat& threat = t.mainThreat();
    if (is_null(threat.entity) || !threat.IsValid(t.threatMemoryTime())) return aim;
    aim.sees = threat.canSee;
    aim.last_seen = threat.lastSeenPosition;
    aim.seen_ago = ::game::Time::get_timeSinceLevelLoad() - threat.lastSeenTime;
    aim.player = player_of(threat.entity);
    if (aim.player != rep::kNoPeer) {
        aim.at = TurretAim::At::Player;
        return aim;
    }
    if (auto* manager = standing<::game::AIManager>(); manager && manager->sosigs())
        for (::game::Sosig* s : *manager->sosigs())
            if (il2::alive(s) && same(s->AIEntity_backing(), threat.entity)) aim.enemy = host.entity_of(s);
    if (aim.enemy != rep::kNoEntity) {
        aim.at = TurretAim::At::Enemy;
        return aim;
    }
    // Something that has no name for the others: they get the place.
    aim.at = TurretAim::At::Place;
    aim.last_seen = threat.GetPerceivedPosition();
    aim.sees = false;
    aim.seen_ago = 0;
    return aim;
}

// ---- client

void LevelTurrets::aim(const Client& client, double now) {
    find();
    if (!all_.empty()) {
        rep::Replicator& registry = app::registry();
        const float level_time = ::game::Time::get_timeSinceLevelLoad();
        for (One& one : all_) {
            if (!one.works()) continue;
            if (const rep::Entity* e = registry.find(world::find(one.key).entity)) {
                if (const double time = e->stream_time(game::prop_stream::kMoving); time != one.heard) {
                    one.heard = time;
                    client_.read(one.key, e->stream(game::prop_stream::kMoving), now);
                }
            }
            const auto work = [&] {
                ::game::TurretFloorCeiling& t = *one.turret.get();
                if (const TurretOrder* order = client_.order(one.key)) write(one, t, *order, client, level_time, now);
                if (const TurretRest* there = client_.put(one.key, place_of(t), [&] { return state_of(t); })) put(t, *there);
            };
            if (!guard(singles_, "aim a turret", work)) one.failures++;
        }
    }
    aims_.update(now);
}

/// What TurretBase.OnThink would have found out. Everything else a turret does by itself.
void LevelTurrets::write(One& one, ::game::TurretFloorCeiling& t, const TurretOrder& order, const Client& client, float level_time, double now) {
    const TurretAim& aim = order.aim;
    ::game::Entity target{};
    if (aim.at == TurretAim::At::Player) {
        target = ai_entity(aim.player);
    } else if (aim.at == TurretAim::At::Enemy) {
        if (Pose head; client.pose_of(aim.enemy, puppet::kHead, head)) target = entity_of(aims_.at(aim.enemy, head, now));
    } else if (aim.at == TurretAim::At::Place) {
        target = entity_of(aims_.at(world::find(one.key).entity, {aim.last_seen, {}}, now));
    }
    ::game::Threat& threat = t.mainThreat();
    threat.entity = target;
    threat.neutralized = false;
    threat.canSee = aim.sees && !is_null(target);
    if (!aim.sees) threat.lastSeenPosition = aim.last_seen;
    threat.lastSeenTime = level_time - float(order.seen_ago(now));

    // It counts these down by itself and ends their effects then.
    const auto keep = [](bool on, float& timer, auto begin) {
        if (!on) timer = std::min(timer, 0.01f);
        else if (timer > 0) timer = 1;
        else begin();
    };
    keep(aim.shocked, t._EMPedTimer(), [&] { t.IDamagableMachine_EMPHit(1); });
    keep(aim.chaffed, t._chaffBlindTimer(), [&] { t.IDamagableMachine_ChaffHit(1); });
}

}  // namespace coop::enemies::glue
