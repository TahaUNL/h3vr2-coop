// What the fields and events of enemies, drones and turrets contain. Every pair of write() and read() belongs
// together; read() returns false for bytes that no write() has made and changes nothing then.
//
// Not here: the poses of an enemy (posture.hpp) and his wounds (puppet::MarkList).
#pragma once

#include <array>
#include <optional>
#include <string>
#include <vector>

#include "base/bytes.hpp"
#include "base/math.hpp"
#include "game/enemies/posture.hpp"
#include "game/schema.hpp"
#include "rep/types.hpp"

namespace coop::enemies {

/// The whole value of a field, in a buffer that is used again and again.
template <class T>
Bytes pack(std::vector<u8>& buffer, const T& value) {
    buffer.clear();
    Writer w(buffer);
    write(w, value);
    return w.bytes();
}
template <class T>
bool unpack(Bytes bytes, T& value) {
    Reader r(bytes);
    T got{};
    if (!read(r, got) || !r.done()) return false;
    value = std::move(got);
    return true;
}

/// Only the host makes them and changes them.
inline constexpr rep::KindRules kEnemyRules{.kind = game::kEnemy, .name = "enemy", .max_info = 512, .max_state = 4096};
inline constexpr rep::KindRules kDroneRules{.kind = game::kDrone, .name = "drone", .max_info = 16, .max_state = 128};

// ---- enemy

inline constexpr int kMostClothes = 32;
inline constexpr int kMostGrowths = 64;

/// `info` of an enemy: what makes his picture.
struct EnemyInfo {
    std::string profile;       // reference id of his SosigProfile
    i32 seed = 0;              // his growths come out of it
    std::vector<u16> clothes;  // items of the table, in the order in which they were put on
    /// One can talk to him. Every machine has made him by itself, and shows that one; `seed` says who he is (seed_of_person()).
    bool person = false;

    friend bool operator==(const EnemyInfo&, const EnemyInfo&) = default;
};
void write(Writer&, const EnemyInfo&);
bool read(Reader&, EnemyInfo&);

/// enemy_state::kLook
struct Look {
    u8 team = 0;      // AIManager.Team
    u32 worn = 0;     // bit per piece of `clothes`: it is on his body
    u64 growths = 0;  // bit per point where a growth can be: there is one
    /// The pieces that are off and still exist are items now. kNoEntity: destroyed.
    std::array<rep::EntityId, kMostClothes> became{};

    friend bool operator==(const Look&, const Look&) = default;
};
void write(Writer&, const Look&);
bool read(Reader&, Look&);

enum class Body : u8 { InControl, KnockedDown, Dead };

/// enemy_state::kLife. What is broken stays broken, who is dead stays dead.
struct Life {
    Body body = Body::InControl;
    u8 burst = 0;   // bit per link
    u8 cut = 0;     // bit per link: the joint to the one below it is cut
    std::array<u8, puppet::kLinks> force{};  // of the bursts, 0 to 15
    /// The player whose hit it was. kNoPeer: nobody's, or he has left since.
    rep::PeerId killer = rep::kNoPeer;
    double since = 0;  // host time of the last change; sent in hundredths of a second

    bool dead() const { return body == Body::Dead; }
    friend bool operator==(const Life&, const Life&) = default;
};
void write(Writer&, const Life&);
bool read(Reader&, Life&);

/// enemy_state::kWound: the place that he bleeds from. The rate falls by itself on every machine (bled()).
struct Wound {
    float rate = 0;  // mustard per second at the time `since`
    u8 link = puppet::kTorso;
    Vec3 at, direction{0, 0, 1};  // in the space of the link
    double since = 0;  // host time
};
void write(Writer&, const Wound&);
bool read(Reader&, Wound&);

/// The rate that is left of `rate` after so many seconds; 0 when it has stopped. The game's own rule.
float bled(float rate, double seconds);

/// enemy_state::kMood, one byte: the symbol above his head, SosigBody.StatusSymbol.
enum class Mood : u8 { None, InCombat, Investigating, Suppressed, Blinded, Concussed, Unconscious, Fleeing };
void write(Writer&, const Mood&);
bool read(Reader&, Mood&);

// ---- drone

enum class DroneKind : u8 { Weenie, Hauler, Mine };

/// `info` of a drone.
struct DroneInfo {
    u16 item = 0;
    DroneKind kind = DroneKind::Weenie;
    friend bool operator==(const DroneInfo&, const DroneInfo&) = default;
};
void write(Writer&, const DroneInfo&);
bool read(Reader&, DroneInfo&);

/// drone_state::kLife
struct DroneLife {
    enum : u8 {
        kAggressive = 1,
        kBlind = 2,      // its eye is broken
        kGrounded = 4,   // its engine is broken
        kDisrupted = 8,
        kUnstable = 16,
        kShocked = 32,   // EMP
        kChaffed = 64,
        kDestroyed = 128,  // the entity ends right after this
    };
    u8 is = 0;
    rep::PeerId killer = rep::kNoPeer;
    std::vector<rep::EntityId> beams;  // to the enemies whom it helps at the moment, or to the doors that it keeps shut, at most 8
    Pose end;  // where it was when it was destroyed

    bool destroyed() const { return is & kDestroyed; }
    friend bool operator==(const DroneLife&, const DroneLife&) = default;
};
inline constexpr size_t kMostBeams = 8;
void write(Writer&, const DroneLife&);
bool read(Reader&, DroneLife&);

/// drone_stream::kPose
struct DronePose {
    Pose pose;  // world
    u8 cut = 0;
    Pace pace = Pace::Fast;
};
DronePose blend(const rep::Stretch<DronePose>&);
void write(Writer&, const DronePose&);
bool read(Reader&, DronePose&);

// ---- turret: the stream of the entity that the world feature keeps for it

/// Where one stands that its game does not move.
struct TurretRest {
    bool raised = false;  // it is up, or was on its way there
    float lift = 0;       // 0 down in its box, 1 up
    float turned = 0;     // degrees, less than 360

    friend bool operator==(const TurretRest&, const TurretRest&) = default;
};
/// Of any angle.
float full_circle(float degrees);

struct TurretAim {
    enum class At : u8 { Nobody, Player, Enemy, Place };
    At at = At::Nobody;
    rep::PeerId player = rep::kNoPeer;
    rep::EntityId enemy = rep::kNoEntity;
    bool sees = false;
    Vec3 last_seen;        // world; when it does not see him
    float seen_ago = 0;    // seconds; when it does not see him
    bool shocked = false, chaffed = false;
    std::optional<TurretRest> rest = TurretRest{};  // null: it moves, by itself on every machine. To begin with it is in its box

    friend bool operator==(const TurretAim&, const TurretAim&) = default;
};
void write(Writer&, const TurretAim&);
bool read(Reader&, TurretAim&);

// ---- events to the host

/// Number of the event that carries an Order. Deaths and bursts need no event: they are state.
inline constexpr rep::EventKind kOrder = game::kEnemyOrder;

/// game::kSteal, about an enemy: my hand is closed around this piece of his clothes.
struct Steal {
    u8 piece = 0;
    u8 hand = 0;  // 0 left, 1 right
};
void write(Writer&, const Steal&);
bool read(Reader&, Steal&);

/// game::kBodyPull, about an enemy: my hand is closed around this link of his body. Told with every network tick, and once more when it
/// has let go.
struct BodyPull {
    u8 hand = 0;          // 0 left, 1 right
    u8 link = 0;          // of a closed hand, like what follows
    bool closed = false;
    bool strong = false;  // Muscle Meat
    puppet::Hold how;
    float arm = 1;        // how strong he throws: less with much on him
};
void write(Writer&, const BodyPull&);
bool read(Reader&, BodyPull&);

/// game::kGrowthHit, about an infected enemy: a hit of my player has broken what grows on him there.
struct GrowthHit {
    u8 point = 0;  // as in Look::growths
};
void write(Writer&, const GrowthHit&);
bool read(Reader&, GrowthHit&);

/// What a tool of a sandbox does to the world of enemies: only the host can. About an enemy or drone for Remove,
/// about nothing else.
struct Order {
    enum class What : u8 { MakeEnemy, Remove };
    What what = What::MakeEnemy;
    // MakeEnemy: the switches and sliders of the spawner gun
    std::string profile;
    u8 team = 0;
    bool neutral = false, passive = false, immortal = false;
    bool own_stats = false;
    std::array<u8, 7> stats{};  // alacrity, brawn, perception, reflex, coordination, grit, nerve
    Vec3 at;
    float yaw = 0;  // radians

    friend bool operator==(const Order&, const Order&) = default;
};
void write(Writer&, const Order&);
bool read(Reader&, Order&);

}  // namespace coop::enemies
