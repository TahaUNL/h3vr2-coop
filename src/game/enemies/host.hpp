// The host's side: looks at the real enemies and drones once per network tick and writes into the registry what
// is different. Hooks add only what cannot be seen afterwards: who did it, how hard, where a wound is. If a hook
// were missing, everything would still arrive, only without that.
#pragma once

#include <array>
#include <memory>
#include <optional>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "game/enemies/pace.hpp"
#include "game/enemies/posture.hpp"
#include "game/enemies/wire.hpp"
#include "game/puppet/marks.hpp"
#include "rep/replicator.hpp"

namespace coop::enemies {

/// An object of the game, for comparing and for passing on. Never looked into.
using Thing = const void*;

/// Something that he has: in a hand, or hanging on his body where everybody can see it.
struct Belonging {
    Thing item = nullptr;
    int hand = -1;  // 0 left, 1 right, -1 on the body
    int link = 0;   // on the body: at this link, there
    Pose at;

    friend bool operator==(const Belonging&, const Belonging&) = default;
};

/// A real enemy. exists() is asked before anything else but piece(), every time: the game destroys him when it
/// likes.
class RealEnemy {
public:
    virtual ~RealEnemy() = default;
    virtual bool exists() = 0;
    enum class Who : u8 {
        Enemy,
        Person,  // one can talk to him (Sosig.identity): every machine has made him by itself, and all go by this one
        Nobody,  // nobody could show him
    };
    virtual Who who() = 0;
    /// What he was made of. Asked once, before anything has fallen off him.
    virtual EnemyInfo info() = 0;
    /// A person: when he is dead, another one like him comes. Asked also when he himself is gone.
    virtual bool comes_back() = 0;

    struct Reading {
        u8 team = 0;
        u32 worn = 0;     // bits as in Look
        u64 growths = 0;
        Body body = Body::InControl;
        bool dazed = false;     // he staggers about by chance (SosigBody.Concussed)
        bool ground = false;    // a grinder has him
        u8 burst = 0, cut = 0;  // bits as in Life
        Mood mood = Mood::None;
        float bleeding = 0;     // SosigBody.bleedRate
    };
    virtual void read(Reading&) = 0;
    /// World poses of the links that have not burst.
    virtual void pose(puppet::Links&) = 0;
    /// Everything that he has in his hands and visibly on his body.
    virtual void belongings(std::vector<Belonging>&) = 0;

    /// The object of a piece of clothes, also when he himself is gone. Null: destroyed.
    virtual Thing piece(int) = 0;
    /// A player takes this piece of his clothes: off with it, if the game lets players have it. Null: no.
    virtual Thing take_off(int piece, rep::PeerId who) = 0;
    /// A player pulls this out of his hand or pocket. He notices. False: he has not got it (any more).
    virtual bool hand_over(Thing item, rep::PeerId who) = 0;
    /// A hit of a player has broken what grows at this point. Nothing when it is gone already.
    virtual void break_growth(int point) = 0;

    // ---- his body in the hand of a guest, as in that of the host's own player
    /// The hand has closed around this link, with Muscle Meat or without. False: there is nothing to hold.
    virtual bool gripped(int link, bool strong) = 0;
    /// One physics step on the way to where the hand wants it.
    virtual void pull(int link, const puppet::Hold&, bool strong) = 0;
    /// He throws it, as strong as he is. 0: he is gone, and it falls.
    virtual void let_go(int link, float arm) = 0;
    /// This player has a strong hand at each of these two links: a joint between them tears when enough strain is on it. True: one has.
    virtual bool tear(int low, int high, rep::PeerId who) = 0;
};

class RealDrone {
public:
    virtual ~RealDrone() = default;
    virtual bool exists() = 0;
    virtual DroneInfo info() = 0;
    /// Everything but killer, end and kDestroyed.
    virtual void read(DroneLife&) = 0;
    virtual Pose pose() = 0;
};

/// What the host's side needs from the game and from other features.
class HostGame {
public:
    /// Everybody whom this scene has at the moment, also the dead. In any order.
    virtual void list_enemies(std::vector<Thing>&) = 0;
    virtual void list_drones(std::vector<Thing>&) = 0;
    /// This is the hub: the people one can talk to are everybody's here, and nobody else.
    virtual bool only_people() = 0;
    /// The people who were here in this scene and are gone for good. Not whoever has left by himself, freed, through a grinder: in the other games he does that too.
    virtual void missing(std::vector<EnemyInfo>&) = 0;
    /// Null: not now, ask again later.
    virtual std::unique_ptr<RealEnemy> enemy(Thing) = 0;
    virtual std::unique_ptr<RealDrone> drone(Thing) = 0;

    /// Eyes of another player. False: he has no body in this world.
    virtual bool eyes(rep::PeerId, Vec3&) = 0;
    /// He is dead: his eyes are nowhere, and he may stand unseen beside anybody who lives, also beside our own player.
    virtual bool looks_on(rep::PeerId) = 0;
    /// Of our own player. False: he does not live.
    virtual bool own_eyes(Vec3&) = 0;
    /// What was made; null for Remove and when nothing came of it. `about`: whom to remove.
    virtual Thing carry_out(const Order&, Thing about) = 0;

    // ---- the items feature
    virtual void held(Thing item, rep::EntityId by, int hand) = 0;
    virtual void carried(Thing item, rep::EntityId by, int link, const Pose& at) = 0;
    /// Nobody has it any more; perhaps it does not exist either.
    virtual void let_go(Thing item) = 0;
    /// Into the hand of a player who has asked for it.
    virtual void give(Thing item, rep::PeerId to, int hand) = 0;
    /// kNoEntity: not yet, or never.
    virtual rep::EntityId entity_of(Thing item) = 0;

    /// Runs the step. False: it has thrown; the error is written down.
    virtual bool attempt(const char* what, void (*step)(void*), void* context) = 0;

protected:
    ~HostGame() = default;
};

class Host {
public:
    Host(rep::Replicator&, HostGame&);
    ~Host();
    Host(const Host&) = delete;
    Host& operator=(const Host&) = delete;

    /// Everything that is known belongs to the old world.
    void world_opened();
    /// This feature was away for a while: what it had said then goes, and everybody is told of anew.
    void begin_again();
    /// The items feature was away for a while and has forgotten who has what: with the next tick it hears it once more.
    void tell_belongings_again();
    /// At the end of every frame in which the scene of the world stands here and enemies are shared in it.
    void late(double now);
    /// Before every physics step, on the same condition.
    void physics_step();

    // ---- from the registry
    void event(rep::Entity* about, rep::EventKind, Bytes, rep::PeerId from, double time);
    void peer_left(rep::PeerId);
    float priority(const rep::Entity&, rep::PeerId receiver) const;

    // ---- from hooks, when the game has just done it. Unknown things are ignored.
    void wounded(Thing enemy, const puppet::Mark&);
    /// Healing takes the paint off: `share` 1 is all of it.
    void healed(Thing enemy, float share);
    void bleeds(Thing enemy, int link, Vec3 at, Vec3 direction);
    /// `force`: 0 to 1.
    void burst(Thing enemy, int link, float force);
    void died(Thing enemy, rep::PeerId killer);
    void destroyed(Thing drone, rep::PeerId killer, const Pose& where);

    /// A spawner gun of our own player has made him. gun_may_make() was asked before.
    void made_by_gun(Thing enemy) { from_guns_.push_back({enemy}); }
    /// Guns can fill a scene until nobody moves any more: at most this many of theirs live at a time.
    static constexpr int kMostFromGuns = 12;
    bool gun_may_make() const;

    // ---- for others
    rep::EntityId entity_of(Thing enemy_or_drone) const;
    /// Null: no such entity, or he is gone.
    RealEnemy* enemy(rep::EntityId) const;
    RealDrone* drone(rep::EntityId) const;
    /// One of kMerchants.
    bool is_merchant(rep::EntityId) const;
    /// Every guest who has hold of him holds nothing any more, and he falls without being thrown. These hands get hold of him again when they have been open.
    void out_of_their_hands(rep::EntityId);
    bool pose_of(rep::EntityId, int link, Pose& out) const;
    /// In this network tick a sample of him is due: the time for a sample of what he carries as well.
    bool due(rep::EntityId enemy) const;
    /// Seconds between two of them.
    double interval(rep::EntityId enemy) const;
    /// A hand of a player holds a blade in him.
    void led_by_a_blade(rep::EntityId);
    /// Takes it from whoever has it, for this player. False: no enemy has it.
    bool let_player_take(Thing item, rep::PeerId who);
    /// How many there are now.
    size_t enemies() const { return enemies_.size(); }
    size_t drones() const { return drones_.size(); }

private:
    struct Common;
    struct Enemy;
    struct Drone;

    template <class F>
    bool attempt(const char* what, F&& f) {
        using Function = std::remove_reference_t<F>;
        return game_.attempt(what, [](void* c) { (*static_cast<Function*>(c))(); },
                             const_cast<void*>(static_cast<const void*>(&f)));
    }
    void find_new(double now);
    void add_enemy(Thing);
    void add_drone(Thing);
    void share_out_paces(double now);
    float nearest_player(Vec3) const;

    void look(Enemy&, double now);
    void look(Drone&, double now);
    void tell_of_the_missing();
    void stirs(Enemy&, double seconds);
    void look_at_life(Enemy&, const RealEnemy::Reading&);
    void look_at_clothes(Enemy&, const RealEnemy::Reading&);
    void look_at_bleeding(Enemy&, const RealEnemy::Reading&);
    void look_at_belongings(Enemy&);
    void send_posture(Enemy&, double now);
    void send_pose(Drone&, double now);
    void finish(Enemy&);
    void finish(Drone&);
    void publish(Enemy&, double now);
    void publish(Drone&);

    Enemy* find_enemy(Thing) const;
    Enemy* find_enemy(rep::EntityId) const;
    Drone* find_drone(rep::EntityId) const;
    void steal(rep::Entity* about, Bytes, rep::PeerId from);
    void growth_hit(rep::Entity* about, Bytes);
    void body_pull(rep::Entity* about, Bytes, rep::PeerId from, double time);
    void order(rep::Entity* about, Bytes);

    rep::Replicator& registry_;
    HostGame& game_;

    std::vector<std::unique_ptr<Enemy>> enemies_;
    std::vector<std::unique_ptr<Drone>> drones_;
    std::unordered_map<Thing, Enemy*> enemy_by_thing_;
    std::unordered_map<Thing, Drone*> drone_by_thing_;
    std::unordered_map<rep::EntityId, Enemy*> enemy_by_id_;
    std::unordered_map<rep::EntityId, Drone*> drone_by_id_;
    std::unordered_map<Thing, double> later_;  // could not be made: when to try again
    std::unordered_set<Thing> untold_;         // nobody hears of them
    bool missed_ = false;                      // those who are gone have been told
    struct FromGun {
        Thing enemy = nullptr;
        int waits = 36;  // ticks until he has to be in the game's list
    };
    std::vector<FromGun> from_guns_;
    std::array<std::optional<Vec3>, rep::kMaxPeers> eyes_{};
    std::array<bool, rep::kMaxPeers> looks_on_{};
    std::optional<Vec3> own_eyes_;  // only while somebody looks on
    /// A guest has him by this link.
    struct Pull {
        rep::PeerId who;
        rep::EntityId enemy;
        BodyPull hand;   // as he has told it last
        double time;     // when that was
        double heard;    // on our clock
        Vec3 speed;      // of the hand, m/s
    };
    /// `opened`: he has opened his hand. Else he is gone, and what he wanted last is no throw.
    void let_go(const Pull&, bool opened);
    template <class F>
    void let_go_if(F&& which, bool opened = false);
    std::vector<Pull> pulls_;
    std::array<std::array<double, 2>, rep::kMaxPeers> opened_{};  // when each hand of a guest has let go
    std::array<std::array<rep::EntityId, 2>, rep::kMaxPeers> taken_out_of_{};  // who has been taken out of it, and it does not know that yet
    double now_ = 0;
    u64 tick_ = 0;
    u32 made_ = 0;

    // Work memory.
    std::vector<Thing> things_;
    std::vector<Mover*> movers_;
    std::vector<Belonging> has_;
    std::vector<u8> bytes_;
    std::array<std::vector<u8>, 8> fields_;
};

}  // namespace coop::enemies
