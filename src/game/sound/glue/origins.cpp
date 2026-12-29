// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong/InVentO.hpp"
#include "gen/Footlong/PhysicsButton.hpp"
#include "gen/Footlong/Player.hpp"
#include "gen/Footlong/PneumaticStation.hpp"
#include "gen/Footlong/PulseMine.hpp"
#include "gen/Footlong/SerializableObjectRoot.hpp"
#include "gen/Footlong/SimpleFlyingRobit.hpp"
#include "gen/Footlong/Sosig.hpp"
#include "gen/Footlong/SosigBody.hpp"
#include "gen/Footlong/SosigBrain.hpp"
#include "gen/Footlong/SosigLink.hpp"
#include "gen/Footlong/Store.hpp"
#include "gen/Footlong/StoreBox.hpp"
#include "gen/Footlong/StoreCheckOut.hpp"
#include "gen/Footlong/TippyTerminal.hpp"
#include "gen/Footlong/Vendo.hpp"
#include "gen/Footlong/Weenie.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/RectTransform.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.PhysicsModule/CapsuleCollider.hpp"
#include "il2/il2.hpp"

#include "game/sound/glue/origins.hpp"

#include <algorithm>

#include "base/mutation.hpp"
#include "game/bodies/bodies.hpp"
#include "game/enemies/enemies.hpp"
#include "game/items/items.hpp"
#include "game/local_player.hpp"
#include "game/scene/scene.hpp"
#include "game/schema.hpp"
#include "game/stores/stores.hpp"
#include "game/world/world.hpp"
#include "mod/module.hpp"
#include "rep/replicator.hpp"

namespace coop::sound::glue::origins {

namespace app = mod::app;
using Is = Source::Is;

namespace {

bool below(::game::Transform* t, ::game::Transform* root) {
    for (; il2::alive(t); t = il2::fast::parent(t))
        if (t == root) return true;
    return false;
}

template <class... T>
bool part_of(::game::GameObject* o) {
    return (... || (il2::get_component_in_parent<T>(o, true) != nullptr));
}

/// The part of my body that is nearest, for app::pose_of().
int part_of_me(Vec3 at) {
    const local::Player& me = local::player();
    const std::pair<int, Vec3> parts[] = {{bodies::kHead, me.eyes.p},
                                          {bodies::kTorso, me.eyes.p + Vec3{0, -0.45f, 0}},
                                          {bodies::kLeftWrist, me.hand[local::kLeft].wrist.p},
                                          {bodies::kRightWrist, me.hand[local::kRight].wrist.p}};
    const auto farther = [&](const auto& a, const auto& b) { return distance_sq(a.second, at) < distance_sq(b.second, at); };
    return std::min_element(std::begin(parts), std::end(parts), farther)->first;
}

/// By a shape of his: everybody who has an entity can be found by these. Who has none is each machine's own.
Source of_shape(::game::Collider* shape) {
    Source s;
    mod::Identity who;
    if (!il2::alive(shape) || !app::identify(shape, who) || !who.entity) return s;
    if (who.entity->kind == game::kEnemy || who.entity->kind == game::kDrone) s.is = Is::Enemy;
    else if (who.entity->kind == game::kPlayer) s.is = Is::Player;
    else return s;
    s.entity = who.entity->id;
    s.part = who.part;
    s.mine = who.mine;
    s.person = s.is == Is::Enemy && enemies::is_person(s.entity);
    return s;
}

Source of_link(::game::SosigLink* link) {
    Source s = of_shape(link->collider().get());
    if (s.is == Is::Unknown && enemies::only_here(link)) s.is = Is::Own;
    return s;
}

/// Of a store that sells to my player alone nobody else sees anything.
Source of_store(Source s, ::game::Store* store) {
    const int n = stores::number(store);
    if (n != 0 && !stores::common(n)) return {.is = Is::Own};
    if (s.is == Is::Machine) s.store = u8(n);
    return s;
}

Source of_drone(::game::GameObject* drone) {
    for (::game::Collider* shape : *il2::get_components<::game::Collider>(drone, il2::kChildren | il2::kInactiveToo))
        if (const Source s = of_shape(shape); s.is == Is::Enemy) return s;
    return {};
}

Source of_item(::game::GameObject* part) {
    Source s;
    s.is = Is::Item;
    s.entity = items::entity_of(part);
    s.mine = items::mine(part);
    s.carried = items::carried_by_me(part);
    s.settling = items::settling(part);
    auto* box = s.entity == rep::kNoEntity ? il2::get_component_in_parent<::game::StoreBox>(part, true) : nullptr;
    return box && box->purchasable() && !box->purchased() && il2::alive(box->store().get()) ? of_store(s, box->store()) : s;
}

}  // namespace

Source of(::game::Transform* t) {
    Source s;
    if (!il2::alive(t)) return s;
    ::game::GameObject* object = t->get_gameObject();
    // The body of somebody and the hard parts that he wears are one for the physics, and so his head counts as his helmet. But it is his voice.
    auto* link = il2::get_component_in_parent<::game::SosigLink>(object, true);
    if (link && !il2::get_component_in_parent<::game::SerializableObjectRoot>(object, true) && !COOP_MUT("a_helmet_speaks")) return of_link(link);
    // An item in a holster of mine hangs on my rig, so items first.
    if (items::is_item(object) && !COOP_MUT("what_hangs_on_me_is_me")) return of_item(object);
    if (::game::Player* rig = local::rig(); rig && below(t, rig->get_transform())) {
        s.is = Is::Me;
        s.entity = bodies::entity_of(app::self());
        s.part = part_of_me(il2::fast::position(t));
        return s;
    }
    if (link) return of_link(link);
    if (auto* drone = il2::get_component_in_parent<::game::Weenie>(object, true)) return of_drone(drone->get_gameObject());
    if (auto* hauler = il2::get_component_in_parent<::game::SimpleFlyingRobit>(object, true)) return of_drone(hauler->get_gameObject());
    if (auto* mine = il2::get_component_in_parent<::game::PulseMine>(object, true)) return of_drone(mine->get_gameObject());
    // What everybody works for himself: screens, the machines behind them, tubes with their levers, buttons.
    if (COOP_MUT("machines_are_walls")) {
        s.is = Is::Level;
        return s;
    }
    if (auto* scanner = il2::get_component_in_parent<::game::StoreCheckOut>(object, true)) {
        s.is = Is::Machine;
        return of_store(s, scanner->store());
    }
    if (il2::is<::game::RectTransform>(t) ||
        part_of<::game::Vendo, ::game::PneumaticStation, ::game::TippyTerminal, ::game::PhysicsButton>(object)) {
        s.is = Is::Machine;
        return s;
    }
    // The shutter of the stash moves on every machine for whoever stands there, and sounds there; the page that comes on in it is worked by one.
    if (il2::get_component_in_parent<::game::InVentO>(object, true)) s.is = COOP_MUT("shutters_are_told") ? Is::Machine : Is::Level;
    if (world::key_of(object) != 0) s.is = Is::Level;
    return s;
}

Source of_mouth(::game::SosigBrain* brain) {
    ::game::Sosig* he = brain->sosig();
    ::game::SosigBody* body = il2::alive(he) ? he->body().get() : nullptr;
    ::game::SosigLink* head = il2::alive(body) ? body->get_HeadLink() : nullptr;
    return il2::alive(head) ? of(head->get_transform()) : Source{};
}

/// Enemies come out of it at the host only; in the hub everybody has his own people.
Source of_tube() {
    Source s;
    s.is = Is::Level;
    s.mine = app::is_host() && scene::current().kind != scene::Kind::Hub;
    return s;
}

Source of_grinder(::game::Sosig* victim) {
    Source s;
    s.is = Is::Level;
    ::game::SosigBody* body = il2::alive(victim) ? victim->body().get() : nullptr;
    if (!il2::alive(body) || !body->links()) return s;
    for (::game::SosigLink* link : *body->links())
        if (il2::alive(link))
            if (const Source his = of_link(link); his.is == Is::Enemy) {
                s.mine = his.mine;
                break;
            }
    return s;
}

Nearby around(Vec3 at, float reach) {
    Nearby near;
    const local::Player& me = local::player();
    // (Who is dead makes no sound: what is heard beside his hand is somebody else's.)
    if (me.there && (!scene::ghost() || COOP_MUT("a_ghost_makes_noises")))
        for (const local::HandState& hand : me.hand) near.to_hand = std::min({near.to_hand, distance(at, hand.palm), distance(at, hand.wrist.p)});
    app::registry().each(game::kItem, [&](rep::Entity& e) {
        Pose pose;
        if (!app::pose_of(e.id, 0, pose) || distance(pose.p, at) > reach) return;
        (e.owner == app::self() ? near.mine : near.others) = true;
    });
    return near;
}

}  // namespace coop::sound::glue::origins
