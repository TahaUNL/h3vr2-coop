// All decisions about shots, hits, blasts and damage. The rules are in docs/COMBAT.md. Knows no class of the game: what it
// needs is behind Port.
//
//     hooks: shot_begins … shot_ends, projectile_made, judge, exploded …    what the game does here
//     event():   from inside Replicator::receive(), only takes notes
//     update():  what the others have sent happens
//     late():    what my player has done is sent
#pragma once

#include <array>
#include <deque>
#include <optional>
#include <string>
#include <vector>

#include "base/mutation.hpp"
#include "game/combat/claims.hpp"
#include "game/combat/filter.hpp"
#include "game/combat/limits.hpp"
#include "game/combat/port.hpp"
#include "game/combat/shots.hpp"

namespace coop::combat {

/// An event of the game's EventTracker, which feeds statistics, score and work orders.
struct Deed {
    enum class What : u8 {
        Shot,  // Shoot: always counts
        Harm,  // Kill, TakeDamage, HitWithProjectile, HitWithMelee: they name who did it
        Other,
    } what = What::Other;
    bool to_me = false;                 // it has happened to my player
    rep::PeerId culprit = rep::kNoPeer; // Harm: the player behind it; none: an enemy, a trap, nobody
};
/// May it count for my player? Everybody's account holds what he has done and suffered himself.
bool counts_for_me(const Deed&, rep::PeerId self);

/// Since the start of the session, for the log.
struct Counts {
    u32 shots_sent = 0, shots_shown = 0, shots_missed = 0;
    u32 claims_sent = 0;    // of my player, on anybody
    u32 claims_applied = 0; // of others, here
    u32 claims_passed = 0;  // on the host, to their victims
    u32 repeated = 0, unreadable = 0;
    u32 answered = 0;       // my claims that have counted
    u32 blasts_told = 0, blasts_shown = 0, blasts_lost = 0;
    u32 swings_told = 0, swings_hit = 0;  // of enemies; those that hit me
    /// Hits of projectiles that nobody here has seen being made. Those that flew already when the session began are
    /// among them; if it goes on growing, the numbers of the game do not mean what we think, and pictures can hurt.
    u32 strangers = 0;
    std::array<u32, size_t(Refusal::kCount)> refused{};   // here, as the host
    std::array<u32, size_t(Refusal::kCount)> rejected{};  // my claims, by whoever had to decide

    /// "shots 12 out 30 shown 1 missed, claims …", with the reasons of what was refused.
    std::string text() const;
};

class Core {
public:
    /// `seed`: any number that differs from start to start.
    Core(Port&, u32 seed);

    // ---- life
    void session_started();
    void session_ended();
    /// Nothing of the old world counts any more. Projectiles that fly go on.
    void world_opened();
    void peer_left(rep::PeerId);
    const Counts& counts() const { return counts_; }

    // ---- the game fires on this machine
    /// FirearmBase.Fire, SimpleGun.Fire and SosigGun.TryToFire begin and end. `start`: who, with what, from where.
    void shot_begins(rep::EntityId gun, const Shot& start);
    void shot_ends();
    ShotRecorder& recorder() { return recorder_; }
    /// SosigGun has thrown this object instead.
    void launched(i32 object, const Flight&);
    /// A function of the game makes projectiles that are not my player's (TurretBase.Fire), or something explodes. `by`: the player
    /// who has thrown it, also when that is my own. `doer`: whose deed it is all the same, where that is known: he has had it in his hand last, or has shot the drone.
    void enter(Tag, rep::PeerId by = rep::kNoPeer, rep::PeerId doer = rep::kNoPeer);
    void leave();
    /// The game works off what this one has done some time ago, until acts(kNoPeer): the pull of his grenade, or a hit of this projectile.
    void acts(rep::PeerId by) { acting_ = by; }
    void strikes(u64 projectile);
    /// combat::whose_deed()
    rep::PeerId deed() const;
    /// The player in whose hand this grenade of an enemy's launcher has been last. kNoPeer: in nobody's.
    rep::PeerId hand_of_launched(i32 object) const;
    /// What another player has thrown explodes at this moment.
    bool foreign() const { return !scopes_.empty() && another(scopes_.back().by); }
    /// And it must not do anything to mine.
    bool spares_me() const { return !scopes_.empty() && spares(scopes_.back().by, self_) && !COOP_MUT("pressure_knows_no_friends"); }

    /// Friendly fire is off, and `by` is another player than `whom`: nothing that he does hurts that one. What a player does to himself hurts,
    /// and so does an enemy and what belongs to nobody (`by` none). Who has left is nobody any more (`whom` none).
    bool spares(rep::PeerId by, rep::PeerId whom) const;
    /// My weapon has struck this one a moment ago and is pushed on. A guard gives way then, and its claw is not in him; his picture does not.
    bool pushed_on(::game::Component* weapon, rep::PeerId victim) const;
    /// After Ballistics.Spawn, before anything else.
    void projectile_made(u64 id, Vec3 velocity);

    // ---- the game reports hits
    struct Verdict {
        bool keep = true;          // the game may see it
        bool show = false;         // it has to be seen and heard anyway
        std::optional<Told> told;  // it has met the body of my player, of which the game knows nothing: it is to hear of this instead
        bool harmless = false;     // it was another player's, on somebody whom it does not hurt: what is shown shows that
        bool cows = false;         // host: the game does not get it, but enemies near by have heard it strike, and duck
    };
    /// Every contact of every projectile, before the game acts on it. `collider`: what was hit, or for a Move what it
    /// moves through; 0: nothing. Ask for the whole frame first and take out afterwards: when the game throws in between,
    /// the frame has to be as it was, but for what tag_of() does not call mine, which has to go.
    Verdict judge(u64 projectile, i32 collider, const Contact&);
    Tag tag_of(u64 projectile) const { return projectiles_.find(projectile).tag; }
    /// All puppets that were hit in this frame, from puppet::Hits, once per frame.
    void enemy_struck(rep::EntityId enemy, std::span<const puppet::Hit>);
    void player_struck(rep::PeerId, std::span<const puppet::Hit>);
    /// What an enemy's weapon touches of my player, in the words of the game. It strikes his body where one sees it, and the game's boxes as
    /// well: they are thicker, and nobody who fights with a club is to miss him more often than alone.
    struct Blow {
        Box box = Box::Torso;
        std::optional<Vec3> at;  // world; none: only the box, and where on it the game finds out itself
    };
    /// The weapon reaches this far. None: it touches nothing of him.
    std::optional<Blow> struck_by(const Stick& weapon);
    /// Instead of Weenie.BluntHit on the picture of a drone. `frame`: of its first collider; `at` and `normal` in the world.
    void drone_struck(rep::EntityId, const Pose& frame, Item weapon, float strength, u8 sound, Vec3 at, Vec3 normal);

    // ---- other things that happen here
    /// Something of mine explodes. `thing`: its instance id. False: it has done so before (a hand grenade can explode twice
    /// in one frame). Then it must not happen here either, because nobody else will see it.
    bool explodes(i32 thing, Blast);
    /// The same for what was launched(). It must be asked before the thing is marked as exploded, and only once.
    bool launched_explodes(i32 object, const Pose&);
    void enemy_swings(rep::EntityId enemy, const Swing&);
    void crushed(const Capsule&);

    // ---- the accounts
    /// Host: the game reports damage to an enemy (event TakeDamage) that another player has done, by a claim that is being
    /// applied or by a fragment of his grenade. He is told.
    /// `bare`: by his bare hand, and the game names nobody.
    void damage_by(rep::PeerId, rep::EntityId enemy, float amount, bool bare = false);
    /// Host: he dies in this moment. Whoever has hurt him hears of that first, for what comes after his death does not count any more.
    void dies(rep::EntityId enemy);
    /// True: raise the game's Kill event for it with my player as the source. Once per enemy. Damage to it that has not
    /// been credited yet is credited by this call: afterwards it would undo a kill in some work orders.
    bool credits_kill(rep::EntityId enemy, rep::PeerId killer);
    /// The last that my player has done to him he has done with his bare hand. Of whom he kills like that the game says that nobody did it: work orders count it, the score does not.
    bool with_bare_hand(rep::EntityId enemy) const;

    // ---- frame
    void event(rep::EntityId about, rep::EventKind, Bytes, rep::PeerId from, double time);
    /// `now`: this machine's own clock.
    void update(double now);
    void late(bool network_tick);
    /// The game has made a new world for its projectiles: their numbers begin anew.
    void other_ballistics() { projectiles_.clear(); }

    /// For things without an entity (combat.hpp).
    void show(const Shot&, rep::EntityId gun, rep::PeerId from, Tag);
    void show(const Blast&, rep::PeerId from);

private:
    struct Incoming {  // a claim that has passed all checks
        enum class On : u8 { Me, Enemy, Drone } on;
        rep::PeerId attacker;
        rep::EntityId about;
        PlayerHit player;
        EnemyHit enemy;
        DroneHit drone;
        double said = 0;   // of an enemy: by the host's clock
        double heard = 0;  // and when that was here, by our own
        bool of_the_absence = false;  // said while this machine stood still together with its clock: then nothing here has done it
    };
    struct Explosion {
        Blast blast;
        rep::PeerId from;
        double time;
        double said;             // the same by his clock, also if that seems to be later than now
        bool of_the_absence;     // the host's headset was off when this was said
        rep::PeerId hand = rep::kNoPeer;  // in whose it has been last
        double asked = -1;       // when its moment had come, by our own clock
    };
    struct Strike {  // an enemy's weapon that is in motion
        rep::EntityId enemy;
        Swing swing;
        double start, said;
        bool tested = false;
        Stick last;
        double last_at = 0;
    };
    struct Launch {
        u32 number;  // of the shot
        i32 object;
        double since;
        double seen;      // the moment for which its place is known, on the clock of whoever has said it
        Shot shot;        // what to say about it again and again
        rep::PeerId mover = rep::kHost;  // who has gripped it last: he says where it is. The host, when nobody has or he has left
        rep::PeerId hand = rep::kNoPeer;  // in whose it has been last, also when he has left
        bool held = false;               // by me, with the last tick
    };
    struct OnDrone {
        rep::EntityId drone;
        DroneHit hit;
    };

    bool host() const { return self_ == rep::kHost; }
    bool another(rep::PeerId p) const { return p != rep::kNoPeer && p != self_; }
    u32 next_number() { return ++number_ != 0 ? number_ : ++number_; }  // 0 says that there is none
    void forget_everything();

    void take_player_hit(Bytes, rep::PeerId from, double time);
    void take_enemy_hit(rep::EntityId, Bytes, rep::PeerId from, double time, bool of_the_absence);
    void take_drone_hit(rep::EntityId, Bytes, rep::PeerId from, double time);
    void take_result(rep::EntityId, const HitResult&);
    void credit_next_damage();
    bool credited(rep::EntityId enemy) const;
    void refuse(rep::PeerId attacker, u32 number, rep::EntityId about, Refusal);
    void answer(rep::PeerId attacker, rep::EntityId about, HitResult&);

    void suffer(const PlayerHit&);
    void repeat_on_enemy(rep::EntityId, const EnemyHit&, rep::PeerId attacker);
    void repeat_on_drone(rep::EntityId, const DroneHit&, rep::PeerId attacker);
    Pose my_part(Part) const;
    Told told_of(Part, Vec3 at);
    void show_waiting_shots();
    /// What an enemy's shot has to be turned by to be meant for me where I am now.
    Quat towards_me(const Shot&) const;
    void fly(const Shot&, rep::PeerId from, double time);
    void send_flights();
    void show_explosions();
    void follow_strikes();
    bool strike_lands(Strike&, double when);

    template <class M>
    bool send(rep::EntityId about, rep::EventKind, const M&, rep::Audience, rep::Delivery);
    void send_player_hits(bool network_tick);
    bool strikes_anew(rep::EntityId, const puppet::Hit& blow);
    /// `thing`: of my player's, that has done it; none: bullets, or his fist, and which one (EnemyHit::fist).
    EnemyBatch& batch_on(rep::EntityId enemy, rep::EntityId thing = rep::kNoEntity, u8 fist = 0);
    void apply(const Incoming&);

    Port& port_;
    u32 number_;
    double now_ = 0;
    bool in_session_ = false;
    rep::PeerId self_ = rep::kNoPeer;
    Counts counts_;
    std::vector<u8> bytes_;

    // what flies here
    Projectiles projectiles_;
    struct Running {
        Tag before;
        rep::PeerId by, doer;
    };
    std::vector<Running> scopes_;
    struct Known {
        i32 collider;
        Struck what;
        bool asked = false;  // whether it can become mine
    };
    std::vector<Known> known_;  // colliders of this frame
    Known& struck(i32 collider);
    struct Entry {
        u64 projectile;
        rep::PeerId player;
        Part part;
        Pose frame;
        Vec3 at;  // world
    };
    std::vector<Entry> entries_;  // where bullets have gone into bodies, in this frame
    bool goes_in(u64 projectile, Struck&, Vec3& at);

    // what my player does
    ShotRecorder recorder_;
    rep::EntityId gun_ = rep::kNoEntity;
    i32 launching_ = 0;
    std::vector<std::pair<rep::EntityId, Shot>> shots_;
    std::vector<Blast> blasts_;
    std::vector<std::pair<rep::EntityId, Swing>> strikes_out_;
    std::vector<Capsule> crushed_;
    std::array<PlayerHit, rep::kMaxPeers> on_players_;
    std::array<puppet::MarkBatch, rep::kMaxPeers> marks_on_players_;
    std::vector<puppet::Mark> here_;  // those of them that the game has painted on my picture of him
    std::vector<OnDrone> on_drones_;
    struct OnEnemy {
        rep::EntityId enemy, thing;
        u8 fist;
        EnemyBatch batch;
    };
    std::vector<OnEnemy> on_enemies_;
    Swings swings_, clubs_;  // the second: what is blunt against pictures of players, every touch of it
    Cuts cuts_;
    std::vector<puppet::Hit> struck_;  // work memory
    std::vector<rep::EntityId> credited_;

    // what the others do
    std::array<Seen, rep::kMaxPeers> seen_;
    std::array<Rates, rep::kMaxPeers> rates_;
    std::deque<Incoming> incoming_;
    std::vector<Incoming> later_;  // strokes of which nobody can say yet whether the host's copy of the weapon does them
    struct Done {
        rep::EntityId enemy;
        float amount;
        bool bare;
    };
    std::deque<Done> earned_;
    std::vector<rep::EntityId> by_hand_;  // whom my player has hurt last with his bare hand
    ShotQueue queue_;
    /// How long ago he has said it. My own clock can have stood still together with the machine: then what they say now tells it.
    double age(rep::PeerId from, double said) const;
    std::array<double, rep::kMaxPeers> newest_{};  // what each of them has said last
    std::vector<Explosion> explosions_;
    std::deque<std::pair<Capsule, rep::PeerId>> capsules_;
    std::vector<Strike> strikes_;
    std::vector<Launch> launches_;  // host: what enemies have thrown. Clients: the copies
    int ticks_ = 0;
    std::vector<i32> exploded_;     // the newest things that have exploded here
    std::vector<u32> burst_;        // the newest launches whose explosion was shown: whatever still comes about them is over
    std::vector<Vec3> velocities_;
    Vec3 head_, head_step_;         // of my player as the last frame has left him, and how far he has gone in it
    struct Earned {
        rep::PeerId player;
        rep::EntityId enemy;
        HitResult result;
    };
    std::vector<Earned> earned_by_others_;
    HitResult* counting_ = nullptr;  // of the claim that is being applied
    rep::PeerId acting_ = rep::kNoPeer;
};

}  // namespace coop::combat
