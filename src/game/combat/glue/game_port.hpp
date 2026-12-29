// The port of the core with the game's classes and the other features. No decisions here.
#pragma once

#include "game/combat/glue/gear.hpp"
#include "game/combat/glue/held_weapons.hpp"
#include "game/combat/glue/me.hpp"
#include "game/combat/glue/pictures.hpp"
#include "game/combat/glue/targets.hpp"
#include "game/combat/port.hpp"
#include "il2/guard.hpp"

namespace game {
struct Collider;
struct SosigHoldable;
}

namespace coop::combat::glue {

class GamePort final : public Port {
public:
    /// What is only to be seen and heard has a guard of its own, so that a sound that cannot be played never stops a damage.
    explicit GamePort(Feature& effects) : pictures(gear), effects_(effects) {}

    Gear gear;
    Pictures pictures;
    Me me;
    HeldWeapons held;
    Targets targets;

    // ---- Port
    rep::PeerId self() const override;
    double host_time() const override;
    double playback(rep::PeerId) const override;
    bool friendly_fire() const override;
    bool send(rep::EntityId about, rep::EventKind, Bytes, rep::Audience, rep::Delivery) override;

    Struck what_is(i32 collider) override;
    bool wake(i32 collider) override;
    bool can_be_hit(rep::PeerId) const override;
    bool part_pose(rep::PeerId, Part, Pose& out) const override;
    Weapon weapon(::game::Component*) override;
    rep::EntityId item_of(::game::Component* weapon) override;
    bool is_mine(rep::EntityId thing) const override;
    u8 fist(::game::Component* weapon) const override;
    led::Stroke stroke(rep::EntityId thing, u8 fist, rep::EntityId enemy, rep::PeerId from, double said, double waited) override;
    bool in_play() const override { return me.in_play(); }
    Vec3 my_eyes() const override { return me.box(Box::Head).frame.p; }
    puppet::Links my_links() const override { return me.links(); }
    float my_height() const override { return me.height(); }
    Vec3 my_hand(int hand) const override { return me.box(hand ? Box::RightHand : Box::LeftHand).frame.p; }
    Shape my_box(Box box) const override { return me.box(box); }
    bool in_sight(Vec3 from, Vec3 to) const override;

    bool muzzle(rep::EntityId gun, int barrel, Vec3& out) override;
    void show_shot(const Shot&, rep::EntityId gun, rep::PeerId from) override;
    u64 fire(const Shot&, Vec3 at, Vec3 velocity, const Culprit&) override;
    i32 launch(const Shot&) override;
    void move_launched(i32 copy, const Flight&) override;
    void remove_launched(i32 copy) override;
    bool holds_launched(i32 object) override;
    void let_go_of_launched(i32 object) override;
    void free_launched(i32 object) override;
    bool flight_of(i32 object, Flight& out) override;
    void noise(Vec3 at, rep::PeerId, bool subsonic, bool suppressed) override;
    void explosion_coming(rep::EntityId thing) override;
    rep::PeerId last_in_hand(rep::EntityId thing) override;
    bool explode(const Blast&, const Culprit&, rep::PeerId hand) override;
    void crush(const Capsule&, rep::PeerId from) override;
    void painted(rep::EntityId enemy, std::span<const puppet::Mark>) override;
    void painted(rep::PeerId player, std::span<const puppet::Mark>) override;

    void spare_me(float seconds) override;
    void really_hit(Vec3 told, Part, Vec3 at) override;
    Harm hit_me(Box, const PlayerHit::Bullets&, const Culprit&) override;
    Harm strike_me(Box, const PlayerHit::Blow&, const Culprit&, std::span<const puppet::Mark>) override;
    void mark_me(std::span<const puppet::Mark>) override;
    void strain_me(int link, float integrity, float severed) override;

    bool enemy_here(rep::EntityId) override;
    bool link_here(rep::EntityId enemy, int link) override;
    bool resist(rep::EntityId enemy, const Culprit&, puppet::Hit&) override;
    void call(rep::EntityId enemy, const Culprit&, const puppet::Hit&) override;
    void paint(rep::EntityId enemy, const puppet::Mark&) override;
    void hit_weapon(rep::EntityId enemy, int hand, float joules) override;
    void push(rep::EntityId enemy, int what, Vec3 push, Vec3 turn) override;
    bool piece_pose(rep::EntityId drone, int piece, Pose& out) override;
    void hit_drone(rep::EntityId, const DroneHit&, const Culprit&) override;

    void credit_damage(rep::EntityId enemy, float amount, bool bare) override;

    bool blade(rep::EntityId weapon, Item, Stick& out) override;
    void blade_sound(rep::EntityId weapon, Item) override;

private:
    Feature& effects_;
    /// What a bullet has struck last in the hand of an enemy: it flies away from there, although he does not hold it any more.
    struct {
        rep::EntityId enemy = rep::kNoEntity;
        int hand = 0;
        il2::Handle<::game::SosigHoldable> weapon;
    } struck_;
};

/// All colliders of a drone, also those that are switched off: their order is the same on every machine.
::game::Collider* piece_of(rep::EntityId drone, int piece);
/// Which of them this is; the first when it is none.
int piece_number(rep::EntityId drone, ::game::Collider*);

}  // namespace coop::combat::glue
