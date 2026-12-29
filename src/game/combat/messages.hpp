// What the machines tell each other about shots, hits and blasts, and how it looks as bytes. Who sends what to
// whom: docs/COMBAT.md, section 10.
//
// Whatever enters a damage goes over bit by bit. decode() is false for bytes that are damaged and for numbers that
// are none; whether the numbers are possible is another question (limits.hpp).
#pragma once

#include <array>
#include <span>
#include <vector>

#include "base/bytes.hpp"
#include "base/math.hpp"
#include "game/puppet/puppet.hpp"
#include "rep/types.hpp"

namespace coop::combat {

/// Place in the table of items (game/content.hpp), the same on every machine.
using Item = u16;
inline constexpr Item kNoItem = 0xFFFF;

/// What can be hit of a player: the links of his body as they are drawn, with the numbers of puppet::Link, and his hands.
enum class Part : u8 { LowerLegs, UpperLegs, Torso, Head, LeftHand, RightHand };
inline constexpr int kParts = 6;
constexpr bool is_hand(Part p) { return p >= Part::LeftHand; }

/// The boxes by which the game counts what hits its player. Which one stands for a place on his body: place.hpp.
enum class Box : u8 { Head, Torso, LeftHand, RightHand };
inline constexpr int kBoxes = 4;

/// A projectile and a surface, with the numbers of the game's ProjectileEvent.
struct Contact {
    enum class Type : u8 { Start, Move, Ricochet, Enter, Exit };
    Type type = Type::Enter;
    u8 depth = 0;                       // surfaces before this one
    Vec3 velocity, after_shell, after;  // m/s, world: before, behind the shell of what was hit, behind all of it
    float mass = 0, mass_after_shell = 0, mass_after = 0;  // kg
    Vec3 at, normal;                    // world, or the space of what was hit: said where it is used
};

/// Joules before the contact. The game sorts the contacts of a hit by this, the weakest first.
float energy(const Contact&);
/// What the contact took away, as the damage formulas of the game see it: joules and newton seconds.
float energy_given(const Contact&);
float momentum_given(const Contact&);
/// What the game pushes with that has a body and was hit (ProjectileCbImpact.ApplyHitForce): N s, world. A quarter when the bullet flies on.
Vec3 push_given(const Contact&);

/// Where something with a body is and how it moves, world.
struct Flight {
    Pose pose;
    Vec3 velocity, spin;  // m/s, rad/s
    bool held = false;    // in somebody's hand: it does not fall, and the picture of that hand does not push it away
};

// Every message begins with a number of its sender, so that one that comes twice counts once (claims.hpp).

/// A gun was fired. About the gun's entity.
struct Shot {
    /// So many projectiles go over one by one. Birdshot has more (up to 202) and goes over as a cone.
    static constexpr int kExact = 20;

    u32 number = 0;
    rep::EntityId enemy = rep::kNoEntity;  // who fired. None: the player who sends it
    Item gun = kNoItem;
    Item ammo = kNoItem;    // the round. None: the gun knows what it fires (enemies' guns, the toy gun of the hub)
    Item device = kNoItem;  // the last thing on the muzzle; it can have a flash and a sound of its own
    u8 barrel = 0;
    bool loud = false;      // it was heard; a gun that fires twice in one frame is heard once
    bool subsonic = false, suppressed = false;
    /// Not projectiles but one thing with a body, which explodes later (Blast::launch). It bounces for seconds, and
    /// nobody could guess where: a message like this comes again and again while it flies.
    bool launched = false;
    u32 launch = 0;         // number of the shot that launched it. 0: this is the shot itself
    u8 grips = 0;           // how often somebody has gripped it since. Whoever was the last says where it is
    Flight flight;          // of what was launched, now
    float smoke = 0, flash = 0;
    Vec3 muzzle;            // world; behind the last muzzle device, where the projectiles start
    int count = 0;          // projectiles
    std::array<Vec3, size_t(kExact)> velocity{};  // m/s, world. More than kExact: the middle of the cone in the first
    float spread = 0;       // of the cone, degrees, as in the game's definition of the round
    u32 seed = 0;
    /// Projectiles of an enemy who sees the player whom he shoots at: that one, and where his head was for the enemy. None: it
    /// was the host's own, or somebody whom he does not see.
    rep::PeerId target = rep::kNoPeer;
    Vec3 aimed;             // world

    bool cone() const { return count > kExact; }
};

/// What my player did to another player: his bullets of one frame, his blows and cuts. To the host, who looks at it
/// and passes it on to the victim.
struct PlayerHit {
    /// All contacts of one frame with one part.
    struct Bullets {
        Part part = Part::Torso;
        Item ammo = kNoItem, gun = kNoItem;  // of the weakest contact: its settings and its source count for all
        float speed = 0;                     // of that projectile at the muzzle
        std::vector<Contact> contacts;       // `at` and `normal` in the space of the part, as the attacker saw it
    };
    struct Blow {
        Part part = Part::Torso;
        Item weapon = kNoItem;  // none: a fist
        float amount = 0;       // before armour and difficulty
        Vec3 at;                // in the space of the part
        Vec3 direction;         // world
    };
    /// What it would have done to the limbs of an enemy (bodies::strain()).
    struct Strain {
        float integrity = 0, severed = 0;
    };

    u32 number = 0;
    rep::PeerId attacker = rep::kNoPeer, victim = rep::kNoPeer;
    std::vector<Bullets> bullets;
    std::vector<Blow> blows;
    std::vector<puppet::Mark> marks;  // from blows and cuts, as painted on his body at the attacker's
    std::array<Strain, puppet::kLinks> strain{};

    bool empty() const;
    void clear();
};

/// What the game's hit code wanted to do to an enemy, call by call, since the last network tick. To the host, about
/// the enemy. Everything of a puppet::Hit goes over but `weapon` and `strength`; the calls of one stroke stay together
/// and in order.
struct EnemyHit {
    u32 number = 0;
    /// What my player has done it with, when it is a thing of his that strikes: a blade, a club, the butt of a gun. The host's copy of it can have done the same already
    /// (game/led). None: bullets, or his fist.
    rep::EntityId thing = rep::kNoEntity;
    /// His bare hand has done it: 1 the left one, 2 the right one. The host has a copy of that too.
    u8 fist = 0;
    std::vector<puppet::Hit> calls;   // no Paint among them
    std::vector<puppet::Mark> marks;  // as painted on his picture at the attacker's
    std::array<float, 2> on_weapon{}; // joules of my bullets on what he has in his left and in his right hand
    /// What my bullets have pushed: his links, and what he has in his left and in his right hand. His picture does not give way, he does. All that
    /// has met one of them since the last tick is one push and one turn about its origin, in the world: he goes where the bullet has flown,
    /// however he has turned since.
    struct Push {
        Vec3 push;  // N s
        Vec3 turn;  // N m s
        friend bool operator==(const Push&, const Push&) = default;
    };
    static constexpr int kPushed = puppet::kLinks + 2;
    std::array<Push, size_t(kPushed)> pushes{};

    bool empty() const { return calls.empty() && marks.empty() && on_weapon == std::array<float, 2>{} && pushes == std::array<Push, size_t(kPushed)>{}; }
};

/// My bullets of one frame, or my blow, hit a drone. To the host, about the drone.
struct DroneHit {
    u32 number = 0;
    u8 piece = 0;               // which of its colliders
    Item ammo = kNoItem, gun = kNoItem;
    float speed = 0;
    std::vector<Contact> contacts;  // empty: a blow. `at`, `normal`: in the space of the piece
    float strength = 0;         // of a blow
    u8 sound = 0;               // MeleeWeapon.BluntSoundClass
    Vec3 at, normal;
};

/// What a hit has done. To the attacker; about the enemy or the drone, about nothing when it was a player.
struct HitResult {
    u32 number = 0;
    u32 claim = 0;              // number of the hit that this answers. 0: none, a fragment of his grenade has done it
    u8 refusal = 0;             // limits.hpp; 0: it counted
    bool dead = false;          // a player, by this
    bool bare = false;          // an enemy, by a bare hand: for the game nobody has done that
    float health = 0;           // a player: what is left
    std::vector<float> damage;  // each one that counted; of an enemy: as the game reports it to the statistics
};

/// Something exploded at the sender's. To all; about nothing, so that it also counts when the thing itself is gone.
struct Blast {
    u32 number = 0;
    Item item = kNoItem;                    // the grenade, or the gun that has launched it
    rep::EntityId entity = rep::kNoEntity;  // of the grenade, while it had one
    rep::EntityId enemy = rep::kNoEntity;   // whose it was. None: a player's
    rep::PeerId by = rep::kNoPeer;          // the player who has thrown it. Not always the sender: it can have gone through other hands since
    u32 launch = 0;                         // number of the Shot that launched it; 0: none
    Pose pose;                              // world
};

/// An enemy strikes. To all, about the enemy. Times in seconds after the event's own.
struct Swing {
    u32 number = 0;
    rep::EntityId weapon = rep::kNoEntity;
    Item item = kNoItem;
    float from = 0, to = 0;  // the weapon hurts whom it touches meanwhile
    float amount = 0;        // before armour and difficulty
};

/// A powerup capsule was crushed. To all; the effect is only for who has done it.
struct Capsule {
    u32 number = 0;
    Item item = kNoItem;
    rep::EntityId entity = rep::kNoEntity;
    u8 hand = 0;  // 0 left, 1 right
    Pose pose;
};

inline constexpr size_t kMostContacts = 255;  // in one message
inline constexpr size_t kMostCalls = 512;
inline constexpr size_t kMostMarks = 64;

/// Appends to `out`. More contacts, calls or marks than allowed are cut off.
void encode(const Shot&, std::vector<u8>& out);
void encode(const PlayerHit&, std::vector<u8>& out);
void encode(const EnemyHit&, std::vector<u8>& out);
void encode(const DroneHit&, std::vector<u8>& out);
void encode(const HitResult&, std::vector<u8>& out);
void encode(const Blast&, std::vector<u8>& out);
void encode(const Swing&, std::vector<u8>& out);
void encode(const Capsule&, std::vector<u8>& out);

/// False: nothing of `out` may be used.
bool decode(Bytes, Shot& out);
bool decode(Bytes, PlayerHit& out);
bool decode(Bytes, EnemyHit& out);
bool decode(Bytes, DroneHit& out);
bool decode(Bytes, HitResult& out);
bool decode(Bytes, Blast& out);
bool decode(Bytes, Swing& out);
bool decode(Bytes, Capsule& out);

}  // namespace coop::combat
