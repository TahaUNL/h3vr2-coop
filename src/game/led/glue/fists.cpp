// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong/HandCollider.hpp"
#include "gen/Footlong/InteractionHand.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/LayerMask.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.PhysicsModule/BoxCollider.hpp"
#include "gen/UnityEngine.PhysicsModule/Physics.hpp"
#include "gen/UnityEngine.PhysicsModule/QueryTriggerInteraction.hpp"
#include "gen/UnityEngine.PhysicsModule/Rigidbody.hpp"
#include "gen/UnityEngine.PhysicsModule/SphereCollider.hpp"
#include "il2/fast.hpp"
#include "il2/il2.hpp"

#include "game/led/glue/fists.hpp"

#include <algorithm>

#include "base/log.hpp"
#include "base/mutation.hpp"
#include "game/local_player.hpp"
#include "game/puppet/puppet.hpp"
#include "game/schema.hpp"
#include "mod/module.hpp"
#include "rep/replicator.hpp"

namespace coop::led::glue {

namespace g = ::game;
namespace app = mod::app;

namespace {
// HandCollider.ExecuteFixedUpdate
constexpr float kFeels = 0.2f;       // metres from the middle of the palm: with nothing solid there the hand is put where it is wanted
constexpr float kHeldUp = 0.03f;     // metres between his hand and that of his game: something is in its way there
constexpr float kFree = 10000, kTouches = 100;  // so much more or less speed in a second, m/s
constexpr i32 kPlayers = 1 << puppet::kLayerOfPlayers;
}  // namespace

Fists::One* Fists::find(rep::PeerId who, items::Hand hand) {
    const auto it = std::ranges::find_if(all_, [&](const auto& one) { return one->who == who && one->hand == hand; });
    return it == all_.end() ? nullptr : it->get();
}

Fists::One* Fists::led_by(const g::HandCollider* palm) {
    if (all_.empty() || !palm) return nullptr;
    const auto it = std::ranges::find_if(all_, [&](const auto& one) { return one->palm.hand.get() == palm; });
    return it == all_.end() ? nullptr : it->get();
}

void Fists::streamed(const rep::Entity& player, items::Hand hand, double now) {
    const rep::FieldId field = rep::FieldId(game::player_stream::kFist + int(hand));
    const double said = player.stream_time(field);
    Wish w;
    if (player.owner == app::self() || !read(player.stream(field), said, w)) return;
    One* one = find(player.owner, hand);
    if (!one) {
        one = all_.emplace_back(std::make_unique<One>()).get();
        one->who = player.owner, one->hand = hand;
        one->lead.stood_still(stood_);
    }
    one->lead.hears(said, w, now);
}

void Fists::ended(rep::PeerId who) {
    std::erase_if(all_, [&](const auto& one) {
        if (one->who != who) return false;
        if (g::HandCollider* copy = one->palm.hand.live()) g::UnityObject::Destroy(copy->get_gameObject());
        return true;
    });
}

void Fists::forget() {
    for (const auto& one : all_)
        if (g::HandCollider* copy = one->palm.hand.live()) g::UnityObject::Destroy(copy->get_gameObject());
    all_.clear();
    leading_ = 0, stood_ = 0;
}

void Fists::stood_still(double until, double now) {
    stood_ = until;
    if (COOP_MUT("his_fist_strikes_once_more")) return;
    for (const auto& one : all_) {
        one->lead.stood_still(until);
        if (one->lead.leads()) end(*one, now);
    }
}

/// Out of the hand of my own player: it has the same shape for everybody. What my player is doing with his is not copied.
bool Fists::make(One& one) {
    if (one.palm.there()) return true;
    g::InteractionHand* mine = local::hand(one.hand);
    g::HandCollider* own = il2::alive(mine) ? mine->collider().get() : nullptr;
    if (!il2::alive(own)) return false;
    auto* object = il2::try_cast<g::GameObject>(g::UnityObject::Instantiate(static_cast<g::UnityObject*>(own->get_gameObject())));
    auto* copy = il2::alive(object) ? il2::get_component<g::HandCollider>(object) : nullptr;
    if (!copy) return false;
    // It begins to go by itself, with my player, only when it is switched on in its first frame. What it touches it hears all the same.
    copy->set_enabled(false);
    one.mass = own->_originalMass();
    one.palm.look(copy);
    copy->_originalMass() = one.mass;
    copy->rigidbody()->set_detectCollisions(true);
    copy->fingerCol()->set_enabled(false);
    // The pictures of the players, his own too: what he does to them his own machine decides. What my player's hand goes through because he is dead stops this one.
    for (g::Collider* shape : *copy->colliders())
        if (il2::alive(shape)) il2::fast::set_excluded_layers(shape, COOP_MUT("his_fist_meets_players") ? 0 : kPlayers);
    return one.palm.there();
}

void Fists::begin(One& one, double now) {
    if (!make(one)) return;
    il2::fast::set_active(one.palm.hand->get_gameObject(), true);
    one.lead.begins(now);
    one.placed = false;
    COOP_DEBUG("blows: hand %d of %d is led", int(one.hand), one.who);
}

void Fists::end(One& one, double now) {
    one.lead.ends(now);
    if (g::HandCollider* copy = one.palm.hand.live()) il2::fast::set_active(copy->get_gameObject(), false);
    COOP_DEBUG("blows: hand %d of %d is not led any more", int(one.hand), one.who);
}

void Fists::update(double now) {
    leading_ = 0;
    for (const auto& kept : all_) {
        One& one = *kept;
        one.lead.frame(app::registry().playback(one.who), now);
        const bool wanted = one.lead.wish() && !one.lead.over() && !beside_one_he_does_not_see(one.who, one.lead.wish()->place.p, one.palm.reach);
        if (wanted && !one.lead.leads()) begin(one, now);
        if (!one.lead.leads()) continue;
        if (!wanted || !one.palm.there()) end(one, now);
        else leading_++;
    }
}

void Fists::goes(One& one, const Pose& wanted, float dt) {
    g::HandCollider* copy = one.palm.hand;
    g::Rigidbody* body = one.palm.body;
    g::Transform* top = one.palm.top;
    const Wish* w = one.lead.wish();
    if (!w || !(dt > 0)) return;
    const i32 solid = copy->collisionMask().m_Mask & ~kPlayers;
    copy->palmCol()->set_isTrigger(true);  // it does not feel itself
    if (!one.placed || length_sq(il2::fast::position(top) - wanted.p) > copy->teleportBackDistance() * copy->teleportBackDistance()) {
        // Nothing hinders a real hand from being held through a wall. That of his game has stayed before it, and there this one begins. Also when only the fingers would be in the
        // wall: what is put into something solid is thrown out of it again, now and then on the other side.
        const Vec3 his = w->place.point(w->centre);
        const bool behind = g::Physics::Linecast(his, wanted.p, solid, g::QueryTriggerInteraction::Ignore);
        const bool in_it = distance(his, wanted.p) > kHeldUp && g::Physics::CheckSphere(wanted.p, one.palm.reach, solid, g::QueryTriggerInteraction::Ignore) && !COOP_MUT("his_fingers_are_in_the_wall");
        const bool held_up = (behind || in_it) && !COOP_MUT("his_hand_is_behind_the_wall");
        const Pose begins{held_up ? his : wanted.p, wanted.q};
        il2::fast::set_pose(top, begins), il2::fast::set_position(body, begins.p), il2::fast::set_rotation(body, begins.q);
        il2::fast::set_velocity(body, {}), il2::fast::set_angular_velocity(body, {});
        if (held_up) copy->OnCollisionStay();  // it touches that already, and presses against it no harder than he does
        one.placed = true;
    }
    const bool near_ = g::Physics::CheckSphere(il2::fast::position(copy->centerPoint().get()), kFeels, solid, g::QueryTriggerInteraction::Ignore);
    copy->palmCol()->set_isTrigger(false);
    const float weighs = one.mass * (one.lead.powers().meat > 0 && !COOP_MUT("his_fist_weighs_what_everybodys_does") ? one.lead.powers().meat : 1);
    if (body->get_mass() != weighs) body->set_mass(weighs);
    if (!near_) {
        il2::fast::set_velocity(body, {}), il2::fast::set_angular_velocity(body, {});
        il2::fast::set_pose(top, wanted), il2::fast::set_position(body, wanted.p), il2::fast::set_rotation(body, wanted.q);
        return;
    }
    const float force = copy->isTouchingAnything().get_Value() && !COOP_MUT("his_hand_never_gives_way") ? kTouches : kFree;
    const Moves moves = pull(il2::fast::pose(top), {il2::fast::velocity(body), il2::fast::angular_velocity(body)}, wanted, {1, force, kFree, false}, dt);
    il2::fast::set_velocity(body, moves.velocity), il2::fast::set_angular_velocity(body, moves.spin);
}

/// HandCollider.OnCollisionEnter: the strength of the contact times all of these.
float Fists::arm(const Powers& p, bool grip, g::HandCollider* palm) { return (p.meat > 0 ? p.meat : 1) * p.weight * (grip ? palm->punchFistDamageMultiplier() : 1); }

}  // namespace coop::led::glue
