// Several machines with the real enemies core on the real replication core, over a bad network: the host with
// the made-up game, up to three clients with pictures that remember what was done to them.
#pragma once

#include <functional>

#include "copies.hpp"
#include "game.hpp"
#include "rep/replicator.hpp"

namespace enemies_test {

inline constexpr float kDt = 1.0f / 72;
inline constexpr double kSecond = 72;  // frames

/// Events of other features that the test needs.
enum : rep::EventKind { kTestHit = kEnemyHit, kTestTake = kAsk };

struct Machine;

/// Host: the ports over the made-up game, and what the items feature does with things.
class HostSide final : public HostGame {
public:
    HostSide(Scene& scene, Random& random) : scene_(scene), random_(random) {}
    rep::Replicator* registry = nullptr;
    const Pose* eyes_of[rep::kMaxPeers] = {};
    bool watches[rep::kMaxPeers] = {};  // he is dead, and may be anywhere
    std::optional<Pose> hosts_eyes;
    bool hub = false;
    int orders = 0;
    int failures = 0;
    bool fail_let_go = false;
    std::vector<std::string> faults;  // calls that no items feature would like

    void list_enemies(std::vector<Thing>&) override;
    void list_drones(std::vector<Thing>&) override;
    bool only_people() override { return hub; }
    void missing(std::vector<EnemyInfo>&) override;
    std::unique_ptr<RealEnemy> enemy(Thing) override;
    std::unique_ptr<RealDrone> drone(Thing) override;
    bool looks_on(PeerId p) override { return eyes_of[p] && watches[p]; }
    bool own_eyes(Vec3& at) override {
        if (hosts_eyes) at = hosts_eyes->p;
        return hosts_eyes.has_value();
    }
    bool eyes(PeerId p, Vec3& at) override {
        if (!eyes_of[p]) return false;
        at = eyes_of[p]->p;
        return true;
    }
    Thing carry_out(const Order&, Thing about) override;
    void held(Thing item, EntityId by, int hand) override;
    void carried(Thing item, EntityId by, int link, const Pose& at) override;
    void let_go(Thing item) override;
    void give(Thing item, PeerId to, int hand) override;
    EntityId entity_of(Thing item) override;
    bool attempt(const char* what, void (*step)(void*), void* context) override;

    /// The items feature's own frame: things that have come free get their entity, dead ones lose it.
    void frame();
    /// Every thing is where the core has said: with the enemy who has it, and with nobody else.
    void compare(const std::string& story);
    void forget_who_has_what() { has_.clear(); }
    void new_world();

private:
    Object& object(Thing t) { return *const_cast<Object*>(static_cast<const Object*>(t)); }
    void need_entity(Object& o);
    struct Has {
        EntityId by = kNoEntity;
        int place = 0;
    };
    Scene& scene_;
    Random& random_;
    std::map<Object*, Has> has_;  // as told by the core
    std::vector<Object*> coming_;  // free since the last frame
};

struct ShownBot final : DronePicture {
    Machine* machine = nullptr;
    EntityId id = kNoEntity;
    double ready_at = 0;
    bool visible = false;
    Pose at;
    DroneLife life;
    ~ShownBot() override;
    bool complete() override;
    void show() override { visible = true; }
    void pose(const Pose& p) override { at = p; }
    void look(const DroneLife& l, bool) override { life = l; }
    void destruct(const Pose& where) override;
};

/// One client.
struct Machine final : ClientGame, rep::Listener {
    ~Machine() { client.reset(); }  // its pictures take themselves out of the lists below
    PeerId id = kNoPeer;
    u32 serial = 0;  // of the player: another one can have the same id later
    class Model* model = nullptr;
    std::unique_ptr<Air::End> link;
    std::unique_ptr<rep::Replicator> registry;
    std::unique_ptr<Client> client;
    std::map<EntityId, Shown*> shown;
    std::map<EntityId, ShownBot*> bots;
    std::map<EntityId, double> items_since;  // when an item was first seen
    std::map<EntityId, int> deaths;
    int without_body = 0;   // deaths of somebody of whom there was no picture
    bool can_build = true;  // false: pictures are never complete
    bool puppets = true;    // false: there are no bodies for pictures
    std::vector<EntityId> got;  // items that came into my hands
    Copies people{*this};
    struct Hand {
        EntityId enemy = kNoEntity;
        int piece = 0;
        double since = 0;
    } hand[2];
    struct OnBody {
        EntityId enemy = kNoEntity;
        int link = 0;
        Pose to;
        bool strong = false;
    } body[2];
    int opened = 0;
    Pose eyes{{0, 1.6f, 0}, {}};
    double world_known = -1, scene_stands_at = -1;
    bool scene_gone = false;
    bool silent = false;
    int fail_next = 0;  // calls of the game that throw
    int failures = 0;

    // ClientGame
    std::unique_ptr<EnemyPicture> picture(EntityId, const EnemyInfo&, u32 worn) override;
    std::unique_ptr<DronePicture> picture(EntityId, const DroneInfo&) override;
    void died(EntityId, const EnemyInfo&, PeerId killer, EnemyPicture*) override;
    void died(EntityId, const DroneInfo&, PeerId killer, DronePicture*) override;
    bool item_shown(EntityId) override;
    bool in_hand(int hand, EntityId& enemy, int& piece) override;
    bool body_in_hand(int hand, EntityId& enemy, BodyPull& how) override;
    void open_hand(int hand) override;
    Vec3 my_eyes() override { return eyes.p; }
    bool attempt(const char* what, void (*step)(void*), void* context) override;

    // rep::Listener
    void world_opened() override;
    void resynced() override { client->resynced(); }
    void spawned(rep::Entity& e) override;
    void despawned(rep::Entity& e) override { client->despawned(e); }
    void owner_changed(rep::Entity& e, PeerId, Bytes args) override;
    void state_changed(rep::Entity& e, rep::FieldId f) override { client->state_changed(e, f); }
    void streamed(rep::Entity& e, rep::FieldId f) override { client->streamed(e, f); }

    void frame();
    void maybe_throw();
    /// Those that stand go with it.
    void switch_puppets(bool on);
    /// The session is over for him, and he stays where he is.
    void session_over();
};

struct Plan {
    u32 seed = 1;
    int clients = 2;
    int sosigs = 8, bots = 3;
    int people = 0, come_back = 0;  // whom one can talk to, and how many of them come out of a tube after their death
    int merchants = 0;              // so many of the first of them are of those whom only the host can harm
    bool hub = false;               // only they are everybody's
    Quality quality;
    bool come_and_go = true;   // players join, leave and stand still
    bool worlds = true;        // the host changes the scene now and then
    bool break_things = false; // the game throws now and then
    double hits_per_second = 6;
};

class Model {
public:
    explicit Model(const Plan&);
    ~Model();

    Plan plan;
    Random random;
    Air air;
    double now = 100;  // not from zero: clocks never start there
    Scene scene;
    HostSide host_side;
    std::unique_ptr<Air::End> host_link;
    std::unique_ptr<rep::Replicator> host_registry;
    std::unique_ptr<Host> host;
    Pose host_eyes{{0, 1.6f, 0}, {}};
    std::vector<std::unique_ptr<Machine>> machines;
    bool scene_stands = true;
    u32 players = 0;
    int wrong_moves = 0;
    std::map<EntityId, Sosig*> by_entity;  // of all worlds
    std::map<EntityId, Bot*> bot_by_entity;
    std::vector<std::unique_ptr<Sosig>> old_sosigs;
    std::vector<std::unique_ptr<Bot>> old_bots;
    // sums over the whole run
    int kills = 0, player_kills = 0, thefts = 0, pulled = 0, bodies = 0, bursts_seen = 0, joins = 0, worlds = 0, destructions = 0;

    void frame();
    void run(double seconds, bool act);
    /// Nothing happens any more until everything has arrived; then everybody sees what is.
    void settle_and_compare();
    void open_world();
    void join();
    void leave(Machine&);
    /// Everybody whom a player has killed was counted once, by that player's machine.
    void check_counts();
    Machine* machine(PeerId p);
    void hit_from(PeerId p);
    void act();

    void fault(const char* format, ...);
    std::string story() const { return testing::format("seed %u, t = %.2f", plan.seed, now - 100); }

private:
    struct HostListener final : rep::Listener {
        Model* model = nullptr;
        void world_opened() override;
        void event(rep::Entity* about, rep::EventKind kind, Bytes bytes, PeerId from, double) override;
        void peer_left(PeerId p) override;
        float priority(const rep::Entity& e, PeerId receiver) override;
    } listener_;
    void compare(Machine&);
    void compare_person(Machine&, const Sosig&, const Shown&);
    /// In every frame: whoever stands stands everywhere, and whoever lies lies everywhere, but for the way there.
    void watch_people();
    std::map<std::pair<PeerId, EntityId>, double> otherwise_;  // since when somebody is not like that
    void bind_entities();
    void killer_has_left(PeerId p);
};

std::vector<rep::KindRules> kinds();

}  // namespace enemies_test
