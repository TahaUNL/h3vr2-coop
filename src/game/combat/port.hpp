// What the decisions of this feature (core.hpp) need from the game, the registry and the other features. The glue does it
// with the game's classes, the tests with a made-up game. No function here decides anything.
//
// Functions may throw when the game does; the core goes on with the next thing in the next frame. Everything is in world
// space unless it says otherwise.
#pragma once

#include <span>

#include "game/combat/filter.hpp"
#include "game/combat/messages.hpp"
#include "game/combat/place.hpp"
#include "game/combat/touch.hpp"
#include "game/led/lead.hpp"
#include "rep/types.hpp"

namespace coop::combat {

/// What a collider belongs to.
struct Struck {
    Thing thing = Thing::Scenery;
    bool here = true;                       // this machine decides about it
    bool person = false;                    // one whom only this machine has: people of the hub, people one can talk to
    // Of a player and a drone only:
    rep::PeerId player = rep::kNoPeer;
    bool boxed = false;                     // of my own: one of the game's boxes, not of the shapes that go with his body
    Part part = Part::Torso;
    rep::EntityId drone = rep::kNoEntity;
    int piece = 0;                          // of the drone: which of its colliders
    Pose frame;                             // of what was hit, as it stands here now; of a picture of an enemy the link or the weapon
    // Of the picture of an enemy: whose link, with all that is worn there; or it is not he, but what he has in this hand (0 left, 1 right).
    rep::EntityId enemy = rep::kNoEntity;
    int link = 0;
    rep::EntityId holder = rep::kNoEntity;
    int hand = 0;
};

/// Who did it, for the source of a damage: a player or an enemy, with what.
struct Culprit {
    rep::PeerId player = rep::kNoPeer;
    rep::EntityId enemy = rep::kNoEntity;
    Item weapon = kNoItem;
    bool bare = false;  // a player with his bare hand: the numbers of the game name nobody then, so the enemy does not know who it was, and no score counts it
};

/// What a hit has done to my player.
struct Harm {
    float before = 0, after = 0;  // health
    bool dead = false;
};

struct Weapon {
    Item item = kNoItem;
    float own_damage = 0;  // to a player, in the hands of an enemy; 0: the game has no number for it
};

class Port {
public:
    virtual ~Port() = default;

    // ---- the registry
    virtual rep::PeerId self() const = 0;
    virtual double host_time() const = 0;
    /// Which moment of him is shown now; 0: none yet.
    virtual double playback(rep::PeerId) const = 0;
    /// The host's word (run::rules). It changes between two frames only.
    virtual bool friendly_fire() const = 0;
    virtual bool send(rep::EntityId about, rep::EventKind, Bytes, rep::Audience, rep::Delivery) = 0;

    // ---- what is there
    virtual Struck what_is(i32 collider) = 0;
    /// Something of somebody else is to become mine, so that my bullet can push it. False: it cannot.
    virtual bool wake(i32 collider) = 0;
    /// Another player can be hit: his body stands here, he lives, and he is not away.
    virtual bool can_be_hit(rep::PeerId) const = 0;
    /// Part of another player as he is seen here.
    virtual bool part_pose(rep::PeerId, Part, Pose& out) const = 0;
    /// The component that puppet::Hit names.
    virtual Weapon weapon(::game::Component*) = 0;
    /// The item that it belongs to. kNoEntity: it is a fist, or nobody else knows of it.
    virtual rep::EntityId item_of(::game::Component* weapon) = 0;
    /// This item is still my player's.
    virtual bool is_mine(rep::EntityId thing) const = 0;
    /// It is my player's bare hand: 1 the left one, 2 the right one. 0: it is none.
    virtual u8 fist(::game::Component* weapon) const = 0;
    /// My player lives and is not in a tube, on his way back, or between two scenes.
    virtual bool in_play() const = 0;
    virtual Vec3 my_eyes() const = 0;
    /// His body as the others see it, and as bullets meet it here.
    virtual puppet::Links my_links() const = 0;
    /// How tall he is, to his eyes: puppet::how_tall().
    virtual float my_height() const = 0;
    virtual Vec3 my_hand(int) const = 0;
    virtual Shape my_box(Box) const = 0;
    /// No wall of the level between the two, as enemies see it.
    virtual bool in_sight(Vec3 from, Vec3 to) const = 0;

    // ---- pictures
    /// False: the gun is not shown.
    virtual bool muzzle(rep::EntityId gun, int barrel, Vec3& out) = 0;
    /// Sound and flash.
    virtual void show_shot(const Shot&, rep::EntityId gun, rep::PeerId from) = 0;
    /// A projectile of the game, with the trail of an enemy's gun if it is his (a player's round brings its own). Returns
    /// its number, 0: there is none. It must not have moved yet.
    virtual u64 fire(const Shot&, Vec3 at, Vec3 velocity, const Culprit&) = 0;
    /// A copy of what an enemy's gun has thrown, that does nothing by itself but fly as Shot::flight says. Returns a name
    /// for it, 0: none.
    virtual i32 launch(const Shot&) = 0;
    /// The real one is there now.
    virtual void move_launched(i32 copy, const Flight&) = 0;
    virtual void remove_launched(i32 copy) = 0;
    /// My player has it in his hand, the real one or the copy.
    virtual bool holds_launched(i32 object) = 0;
    /// Somebody else has gripped it: it goes out of his hand.
    virtual void let_go_of_launched(i32 object) = 0;
    /// Nobody else has it in his hand any more (Flight::held): from now on it moves by itself again, or with my player's hand.
    virtual void free_launched(i32 object) = 0;
    /// Host: what the core was told with launched(). False: it is gone.
    virtual bool flight_of(i32 object, Flight& out) = 0;
    /// Host: enemies hear this shot of another player. The game takes the muzzle of the bare barrel for this; the length of
    /// a suppressor makes no difference to them.
    virtual void noise(Vec3 at, rep::PeerId, bool subsonic, bool suppressed) = 0;
    /// The thing is about to explode here, a moment after its entity has ended: its picture is needed until explode().
    /// From inside the registry's callbacks.
    virtual void explosion_coming(rep::EntityId thing) = 0;
    /// In whose hand it has been last. kNoPeer: that is not known.
    virtual rep::PeerId last_in_hand(rep::EntityId thing) = 0;
    /// The payload prefab of the definition appears at the place and does everything that it does. A real object of the
    /// grenade that stands here goes without a word. `hand`: last_in_hand(), when it was heard of. False: the prefab is still loading, ask again.
    virtual bool explode(const Blast&, const Culprit&, rep::PeerId hand) = 0;
    virtual void crush(const Capsule&, rep::PeerId from) = 0;
    /// My weapon has painted these marks on my picture of him, and this is how they are told. Those that do not come back among his wounds go
    /// from it again: the claim was refused, or never left this machine.
    virtual void painted(rep::EntityId enemy, std::span<const puppet::Mark>) = 0;
    virtual void painted(rep::PeerId player, std::span<const puppet::Mark>) = 0;

    // ---- hits on my player, with the game's own functions. Every field of their DamageSummary has to be filled in: the
    // last one also says how his body falls.
    /// For so many seconds nothing can hurt my player.
    virtual void spare_me(float seconds) = 0;
    /// The game is about to hear of a hit at `told`. Really it was this place, in the space of this part: his wounds go by that.
    virtual void really_hit(Vec3 told, Part, Vec3 at) = 0;
    /// One HitSummary on this box. The contacts as the game is told of them: `at` and `normal` in the world. The part says nothing.
    virtual Harm hit_me(Box, const PlayerHit::Bullets&, const Culprit&) = 0;
    /// PlayerHitbox.MeleeHit, the same way. Of a player's blow the marks are all the wounds that it leaves, also none; that of an enemy leaves the one of the game's rule.
    virtual Harm strike_me(Box, const PlayerHit::Blow&, const Culprit&, std::span<const puppet::Mark>) = 0;
    /// Wounds without damage.
    virtual void mark_me(std::span<const puppet::Mark>) = 0;
    virtual void strain_me(int link, float integrity, float severed) = 0;

    // ---- hits of others on what lives here, on the host
    /// Whether what a guest has told counts, or his weapon stands here itself and has done what it does (led::stroke()).
    /// `fist`: as EnemyHit has it; else the thing.
    virtual led::Stroke stroke(rep::EntityId thing, u8 fist, rep::EntityId enemy, rep::PeerId from, double said, double waited) = 0;
    virtual bool enemy_here(rep::EntityId) = 0;
    /// False: this link of him has burst.
    virtual bool link_here(rep::EntityId enemy, int link) = 0;
    /// Everything that weakens a hit on him (Sosig.ApplyDamageResistModifiers): changes the numbers of a TookDamage. False:
    /// it does not count at all.
    virtual bool resist(rep::EntityId enemy, const Culprit&, puppet::Hit&) = 0;
    /// The leaf function that `call` names, with its numbers. Places are in the space of the link.
    virtual void call(rep::EntityId enemy, const Culprit&, const puppet::Hit& call) = 0;
    virtual void paint(rep::EntityId enemy, const puppet::Mark&) = 0;
    /// A bullet has hit what he has in this hand: strong enough, it is knocked out of it (SosigHoldable.OnHit).
    virtual void hit_weapon(rep::EntityId enemy, int hand, float joules) = 0;
    /// Bullets have pushed this link of him, or what he has or had a moment ago in his left (kLinks) or right hand: N s and N m s about its origin.
    virtual void push(rep::EntityId enemy, int what, Vec3 push, Vec3 turn) = 0;
    /// Where a collider of a drone is. False: the drone is gone, or has no such collider.
    virtual bool piece_pose(rep::EntityId drone, int piece, Pose& out) = 0;
    /// Through the game's own dispatcher. Places in the world.
    virtual void hit_drone(rep::EntityId, const DroneHit&, const Culprit&) = 0;

    // ---- my own account
    /// The game's TakeDamage event for an enemy, with my player as the source.
    virtual void credit_damage(rep::EntityId enemy, float amount, bool bare) = 0;

    // ---- enemies' blows
    /// The part of an enemy's weapon that hurts players, where it is shown now. False: it is not shown.
    virtual bool blade(rep::EntityId weapon, Item, Stick& out) = 0;
    /// The sound of a weapon that has hit my player.
    virtual void blade_sound(rep::EntityId weapon, Item) = 0;
};

}  // namespace coop::combat
