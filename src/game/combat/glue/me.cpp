// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong.Damage/DamageSummary.hpp"
#include "gen/Footlong/HandCollider.hpp"
#include "gen/Footlong/HitSummary.hpp"
#include "gen/Footlong/Player.hpp"
#include "gen/Footlong/PlayerHitbox.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.PhysicsModule/CapsuleCollider.hpp"
#include "il2/il2.hpp"

#include "game/combat/glue/me.hpp"

#include <optional>

#include "game/bodies/bodies.hpp"
#include "game/combat/glue/carrier.hpp"
#include "game/combat/glue/gear.hpp"
#include "game/combat/glue/sources.hpp"
#include "game/items/items.hpp"
#include "game/local_player.hpp"
#include "mod/module.hpp"

namespace coop::combat::glue {

void Me::look() {
    const local::Player& me = local::player();
    if (!me.there || !local::rig()) {
        if (rig_ != 0) forget();
        return;
    }
    if (me.rig == rig_) return;
    forget();
    ::game::Player* rig = local::rig();
    ::game::PlayerHitbox* const boxes[] = {rig->_hitboxHead(), rig->_hitboxTorso(), rig->_hitboxHandLeft(), rig->_hitboxHandRight()};
    for (size_t p = 0; p < boxes_.size(); p++) {
        if (!il2::alive(boxes[p]) || !il2::alive(boxes[p]->_collider().get())) continue;
        ::game::Collider* collider = boxes[p]->_collider();
        boxes_[p] = {il2::Handle<::game::PlayerHitbox>(boxes[p]), il2::Handle<::game::Collider>(collider), collider->GetInstanceID()};
    }
    rig_ = me.rig;
}

void Me::forget() {
    for (Hitbox& b : boxes_) b = {};
    rig_ = 0;
}

std::optional<Box> Me::box_of(i32 collider) const {
    for (size_t b = 0; b < boxes_.size(); b++)
        if (collider != 0 && boxes_[b].id == collider) return Box(b);
    return {};
}

bool Me::has(::game::Collider* c) const {
    if (!il2::alive(c)) return false;
    // The game takes what his hands touch with away from him at the start: they move by themselves.
    return il2::get_component_in_parent<::game::Player>(c, true) || bodies::part_of_me(c) >= 0 ||
           (il2::get_component_in_parent<::game::HandCollider>(c, true) && !COOP_MUT("hands_are_no_part_of_him")) ||
           (items::carried_by_me(c->get_gameObject()) && !COOP_MUT("what_he_holds_is_not_his"));
}

::game::Collider* Me::collider(Box box) const { return boxes_[size_t(box)].collider.live(); }

Shape Me::box(Box box) const {
    ::game::Collider* c = collider(box);
    if (!c) return {};
    auto* capsule = box == Box::Torso ? il2::try_cast<::game::CapsuleCollider>(c) : nullptr;
    return {il2::fast::pose(c->get_transform()), capsule ? capsule->get_height() : 0};
}

float Me::height() const { return puppet::how_tall(local::player().sits, local::player().calibrated, local::player().nodded); }

puppet::Links Me::links() const {
    const local::Player& me = local::player();
    puppet::Links links;
    for (int i = 0; i < puppet::kLinks; i++)
        // Without the bodies nobody sees him otherwise than by this rule.
        if (!bodies::part_pose(mod::app::self(), i, links[size_t(i)])) return puppet::body_links({me.eyes, me.feet.y, me.yaw, height()});
    return links;
}

::game::PlayerHitbox* Me::hitbox(Box box) const {
    ::game::PlayerHitbox* b = boxes_[size_t(box)].hitbox.live();
    if (!b || !local::rig()) il2::fail("a part of me was hit that is not there");
    return b;
}

bool Me::in_play() const {
    const local::Player& me = local::player();
    ::game::Player* rig = local::rig();
    // The game marks him as dead in the middle of a frame, and several hits can come in one.
    return rig_ != 0 && rig && me.there && me.alive && !me.resetting && !rig->_isDead() && bodies::my_life() == bodies::Life::Alive;
}

namespace {

/// Health before, and what is left of it.
class Watch {
public:
    explicit Watch(::game::Player* player) : player_(player), before_(player->_currentHealth()) {}
    Harm result() const { return {before_, player_->_currentHealth(), player_->_isDead()}; }

private:
    ::game::Player* player_;
    float before_;
};

}  // namespace

// PlayerHitbox.OnHit: armour of the side that was hit, the factor of the box, legs, difficulty, sound, death.
void Me::hit(Box box, std::vector<::game::ProjectileEvent>& events) { hitbox(box)->OnHit(summary_of(events)); }

Harm Me::hit(Box box, const PlayerHit::Bullets& b, const Culprit& who, Kind* gun) {
    hitbox(box);
    if (b.contacts.empty()) il2::fail("a hit without a bullet");
    const Watch health(local::rig());

    const Vec3 muzzle = normalized(b.contacts[0].velocity, {0, 0, 1}) * std::max(b.speed, 1.0f);
    const Carrier carrier(projectile_of(b.ammo, gun), muzzle, source_of(who));
    std::vector<::game::ProjectileEvent> events = events_of(b.contacts, carrier.entity(), boxes_[size_t(box)].id);
    hit(box, events);
    return health.result();
}

Harm Me::strike(Box box, const PlayerHit::Blow& b, const Culprit& who, std::span<const puppet::Mark> marks) {
    ::game::PlayerHitbox* const mine = hitbox(box);
    const Watch health(local::rig());

    // As SosigHands.Hand.EvaluateMeleeSwing fills it in: the direction is the velocity of the weapon.
    ::game::DamageSummary summary{};
    summary.amount = b.amount;
    summary.source = source_of(who);
    summary.collider = collider(box);
    summary.position = b.at;
    summary.normal = -b.direction;
    summary.direction = b.direction;
    // A player who has struck has painted all that this leaves. Without a mark of its own it leaves nothing: the game's rule would make a hole of every blow. For an enemy
    // nobody has painted anything, and his clubs and knives go by that rule, as at the host, where the game itself strikes.
    std::optional<bodies::Wounds> wounds;
    const bool painted = who.player != rep::kNoPeer || COOP_MUT("an_enemys_club_leaves_no_mark");
    if (painted && (!marks.empty() || !COOP_MUT("a_blow_without_a_mark_opens_him"))) wounds.emplace(marks);
    mine->MeleeHit(summary);
    return health.result();
}

}  // namespace coop::combat::glue
