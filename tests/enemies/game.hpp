// A made-up game for the enemies: sosigs that walk, bleed, lose limbs and die by the order of calls of the real
// one, drones, and the few things that the items feature does with what enemies have. The hooks of the mod are
// calls of `hooks` at the places where the real ones sit.
#pragma once

#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>

#include "air.hpp"
#include "base/bytes.hpp"
#include "game/enemies/client.hpp"
#include "game/enemies/host.hpp"
#include "game/enemies/people.hpp"
#include "game/schema.hpp"
#include "testing.hpp"

namespace enemies_test {

using namespace coop::enemies;
using namespace coop::game;
using coop::puppet::kLinks;
using coop::puppet::Mark;
using rep::EntityId;
using rep::kNoEntity;
using rep::kNoPeer;
using rep::PeerId;

/// Anything that the items feature could know: a gun, an ammunition cell, a helmet.
struct Object {
    int serial = 0;
    bool destroyed = false;
    enum Where { OnEnemy, Free, WithPlayer } where = OnEnemy;
    PeerId player = kNoPeer;
    EntityId entity = kNoEntity;  // of the item
};

struct Piece {
    Object* object = nullptr;
    u16 item = 0;
    int link = 0;
    bool worn = true, may_steal = false, falls_on_death = false, falls_on_burst = false;
};

/// What a hit does, in the numbers that arrive at the leaf functions of the game.
struct Hit {
    int link = 0;
    float integrity = 0, mustard = 0, bleeding = 0, sever = 0;
    std::vector<Mark> marks;
};

/// Where somebody stands whom one can talk to, on every machine: SosigNPCSpawner.
struct Place {
    EnemyInfo like;            // whoever stands there
    std::vector<Piece> dress;  // … without the objects
    Pose home;
    bool comes_back = false;   // out of a tube, after his death
    bool never = false;        // the host has not found him
    double again_at = -1;
    struct Sosig* he = nullptr;
};

struct Sosig {
    int serial = 0;
    bool destroyed = false;
    EnemyInfo info;
    bool person = false;    // one can talk to him
    bool nobody = false;    // he has no profile
    bool comes_back = false;
    bool dazed = false, ground = false;
    double clear_at = 0;    // … until then
    bool led_before = false;  // in the last frame: he did not move by himself
    Pose home;              // of a person: there he walks when he stands
    bool from_gun = false;
    std::vector<Piece> clothes;
    u8 team = 1;
    u64 growths = 0;
    Body body = Body::InControl;
    double up_at = 0;
    u8 burst = 0, cut = 0;
    float integrity[kLinks] = {100, 100, 100, 100}, severed[kLinks] = {};
    float mustard = 100, bleed_rate = 0, bleed_since = 0;
    PeerId bleeds_for = kNoPeer;  // source of lastBleedHit
    Mood mood = Mood::None;
    Object* hand[2] = {};
    struct Stored {
        Object* object;
        int link;
        Pose at;
    };
    std::vector<Stored> stored;

    puppet::Links links;
    Vec3 velocity;
    float yaw = 0, turning = 0;
    Vec3 loose[kLinks];       // velocity of a link that is not held by a joint
    double despawn_at = 0;    // of a corpse
    // In the hand of a guest.
    u8 gripped = 0;             // one bit for each link that somebody holds
    int grips = 0, pulls = 0;
    std::vector<Vec3> hands;    // where he was wanted, step by step
    float thrown = -1;          // with what strength somebody has let go of him last
    bool stuck = false;         // he does not come along
    float strain = 0;           // in his joints
    bool walks = true;
    int fail_reads = 0;       // the next reads throw

    // For the test: who has killed him, and on which machines that was counted.
    bool killed = false;
    PeerId killer = kNoPeer;
    u32 killer_serial = 0;  // which player had this number then
    bool killer_left = false;
    int counted[rep::kMaxPeers] = {};
    EntityId entity = kNoEntity;
    std::vector<Mark> painted;  // everything that was painted on him
};

struct Bot {
    int serial = 0;
    bool destroyed = false;
    DroneInfo info;
    DroneLife life;
    Pose pose;
    Vec3 velocity;
    float health = 100;
    bool killed = false;
    PeerId killer = kNoPeer;
    u32 killer_serial = 0;
    bool killer_left = false;
    int counted[rep::kMaxPeers] = {};
    EntityId entity = kNoEntity;
};

/// The host's scene.
class Scene {
public:
    explicit Scene(Random& random) : random_(random) {}
    Host* hooks = nullptr;
    double now = 0;
    bool frozen = false;  // nothing moves or happens by itself, except that they bleed
    std::function<u32(PeerId)> serial_of = [](PeerId) { return 0u; };

    std::vector<Place> places;
    std::vector<std::unique_ptr<Sosig>> sosigs;
    std::vector<std::unique_ptr<Bot>> bots;
    std::deque<Object> objects;

    Sosig& spawn_sosig();
    /// Places for so many people, and everybody stands there. The last `come_back` of them are quest givers.
    void open_shops(int people, int come_back, int merchants = 0);
    Sosig& spawn_person(Place&);
    Bot& spawn_bot();
    void step(float dt);
    /// He has left: what still bleeds because of him bleeds for nobody.
    void forget_player(PeerId);

    // The game's own functions, in its own order.
    void hit(Sosig&, const Hit&, PeerId source);
    void hit(Bot&, float damage, PeerId source);
    void damage_integrity(Sosig&, int link, float amount, PeerId source);
    void deplete_mustard(Sosig&, float amount, PeerId source);
    void add_bleeding(Sosig&, float amount, int link, Vec3 at, PeerId source);
    void partially_sever(Sosig&, int link, float amount, PeerId source);
    void explode_link(Sosig&, int link, float amount, PeerId source);
    void sever_link(Sosig&, int link, PeerId source);
    void die(Sosig&, PeerId source);
    void add_damage(Sosig&, const Mark&);
    void remove_wearable(Sosig&, size_t piece, bool destroy);
    void drop(Sosig&, int hand);
    void destroy(Sosig&);
    void destruct(Bot&, PeerId source);

    Object& new_object() {
        objects.push_back({int(objects.size()) + 1});
        return objects.back();
    }

private:
    void pose(Sosig&, float dt);
    void fly(Sosig&, float dt);

    Random& random_;
    int serial_ = 0;
};

/// Standing at this place, or somewhere on the way there: the feet are on the ground.
puppet::Links standing_at(const Pose&);
/// Whoever stands by himself walks to his place, on every machine by the same way.
void walk_home(puppet::Links&, const Pose& home, float dt);
/// The torso falls, and what hangs on it comes along.
void drop_down(puppet::Links&, float dt);

Mark random_mark(Random&, int link);
/// As it arrives at the others.
Mark as_sent(const Mark&);

}  // namespace enemies_test
