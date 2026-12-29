// Two to four machines, each with its own made-up world and its own core, over the real registry and a bad network, and
// what must be true about them: always, and after every quiet moment.
#pragma once

#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "made_up_world.hpp"
#include "rep/memory_link.hpp"
#include "rep/replicator.hpp"

namespace coop::items {

/// Built without optimisation or with the sanitizer: everything takes a hundred times as long.
#if defined(_DEBUG) || defined(__SANITIZE_ADDRESS__)
inline constexpr bool kSlowBuild = true;
#else
inline constexpr bool kSlowBuild = false;
#endif

class Beside;

struct Rules {
    u64 seed = 1;
    int players = 2;
    rep::Way way;                // of every guest
    Mischief mischief;
    double frame = 1.0 / 72;
    bool hub = false;
    int loose = 6;               // things that the level puts out
    int keyed = 2;               // and that every machine makes for itself
    int enemies = 1;             // with something in their hands
    double cards = 0;            // share of the loose things that are cards, and as often a guest comes with a bag on his back
    double locks = 0;            // share of what a player does that has to do with the locks of his holsters
    double bags = 0;             // share of the loose things that are bags, and of what a player does that has to do with an open one
    double deaths = 0;           // … that he dies, and is out until the next level now and then
    bool pouches = false;        // bags go into holsters and can be locked to them
    bool blades = false;         // guests strike enemies, and whoever grips what sticks in one has it in there until he pulls it out
    double skewers = 0;          // share of the deeds that drive a knife into a bag or into another thing, or pull it out of there
    bool trace = false;
    Soul watch = 0;              // tell every change about this one
    bool live = false;           // print the trace at once, for a game that does not come to an end
    std::function<Port&(World&)> between;    // the core sees the world through this
    Beside* beside = nullptr;
    std::function<void(bool begins)> watch_core;  // around everything that the core does in a frame
    double spawns_per_second = 0;            // the registry takes no more new items than that from one machine
    int goods = 0;               // in the hub: boxes that the host's stores 1 and 2 have on their shelves, by turns. And two in a store 3 of each guest's own
    double shopping = 0;         // share of what a player does that has to do with them
    double patience = 0.05;      // so long the registry of the host may contradict itself, while one packet has come and not the next
};

class Party;
class Machine;

/// Another feature beside the items on every machine, called where the mod would call it: before them.
class Beside {
public:
    virtual ~Beside() = default;
    virtual void session_started(Machine&) {}
    virtual void session_ended(Machine&, bool goes_on) { (void)goes_on; }
    virtual void world_opened(Machine&) {}
    virtual void scene_leaving(Machine&) {}
    /// The scripts of the new scene start.
    virtual void scene_starts(Machine&) {}
    virtual void state_changed(Machine&, const rep::Entity&) {}
    /// `here`: the world that the scene belongs to.
    virtual void update(Machine&, rep::WorldId here) { (void)here; }
};

class Machine final : public rep::Listener {
public:
    Machine(Party& party, PeerId id);
    ~Machine();

    Party& party;
    PeerId id;
    std::string name;
    std::unique_ptr<World> world;
    std::unique_ptr<Core> core;
    std::unique_ptr<rep::MemoryLink> link;
    std::unique_ptr<rep::Replicator> registry;
    World::Luggage luggage;
    u8 shut = 0;  // stores of merchants whom he has not found; a bit for each

    /// In the scene of the open world, with a registry that can be used.
    bool playing() const { return phase_ == Phase::Playing && registry && registry->in_world(); }
    bool there() const { return registry != nullptr; }
    /// He can do something: he is out of his tube, and the grinder has not got him yet.
    bool free_to_act() const { return playing() || (registry && phase_ == Phase::OldScene); }
    void connect();
    void leave_scene_at(double when) { leaves_at_ = when; }
    /// The first half of a frame: what the others have done, and the game. After it the player does something; then comes
    /// the second half.
    void begin(double now, double dt);
    void end(double now);
    /// Nothing is heard of him any more, and the others have given him up.
    void vanish();
    /// After say_goodbye(): alone from now on. What he has said last still arrives.
    void leave();
    /// After one of these two: he is with them again, with all that he has on him.
    void come_back();
    /// The feature is switched off here for a while, and all play on.
    void switch_off();
    void switch_on();
    bool off() const { return off_; }
    /// The proper way. True: he is gone.
    bool say_goodbye();
    /// Something of his explodes: for him now, for the others when they hear of it and have waited a little.
    void explode(Thing);
    void start_scene();

    EntityId entity(Thing t) const { return core->entity_of(t); }
    Object* of(EntityId);

    // rep::Listener
    void world_opened() override;
    void resynced() override { if (!off_) core->resynced(); }
    void ended() override;
    void spawned(rep::Entity& e) override;
    void despawned(rep::Entity& e) override;
    void owner_changed(rep::Entity& e, PeerId before, Bytes args) override;
    void state_changed(rep::Entity& e, rep::FieldId f) override {
        if (item(e)) core->state_changed(e, f);
        else if (party_beside()) party_beside()->state_changed(*this, e);
    }
    void streamed(rep::Entity& e, rep::FieldId f) override { if (item(e)) core->streamed(e, f); }
    void refused(std::span<rep::Entity* const> e, Bytes) override { if (!off_) core->refused(e); }
    void event(rep::Entity* about, rep::EventKind k, Bytes b, PeerId from, double) override;
    void peer_left(PeerId p) override { if (!off_) core->peer_left(p); }
    bool approve(PeerId who, std::span<rep::Entity* const> e, Bytes args) override { return (off_ || core->approve(who, e, args)) && !gets_nothing.count(who); }
    std::set<PeerId> gets_nothing;  // on the host: whatever these claim, he says no
    float priority(const rep::Entity& e, PeerId to) override { return item(e) ? core->priority(e, to) : 1; }

    /// All items of the world that he is in. When that ends they can still be read, but nobody finds them any more.
    std::vector<rep::Entity*> around;
    std::map<EntityId, int> owners_told;  // so often he has heard whose it is, from somebody else
    std::set<EntityId> given;     // to him, and into a hand of his
    std::set<EntityId> orphaned;  // whoever had it has left, and he has it since then
    std::set<EntityId> was_away;  // in this frame he has heard that somebody else has had it
    void look_around();

private:
    Beside* party_beside() const;
    void count_bags();
    void write_off_what_lies_with_a_bag();
    void doubt_what_was_left_to_him();
    void is_heard_by_halves();
    /// He goes, and `f` says what can be lost by that. Not the cards.
    void goes(const std::function<void()>& f);
    std::vector<rep::KindRules> kinds_;
    enum class Phase : u8 { Playing, OldScene, Loading, Ready, Alone };
    /// One for the core.
    bool item(const rep::Entity& e) const;

    Phase phase_ = Phase::OldScene;
    double leaves_at_ = 0, loaded_at_ = 0;
    bool told_ready_ = false;
    double ends_at_ = 1e9;  // then he hears that the session is over
    bool off_ = false;
    bool was_away_himself_ = false;  // what he has left behind when he went is with the others
    int played_in_ = -1;  // the scene that he has really been in with the others
    std::vector<std::pair<double, EntityId>> explosions_;  // to be shown then
};

class Party {
public:
    explicit Party(const Rules& rules);
    ~Party();

    Rules rules;
    Ledger ledger;
    rep::MemoryNet net;
    Random random;
    double now = 0;
    std::unique_ptr<Machine> machines[4];
    int scene = 0;               // how many the host has opened
    u8 common = 3;               // the stores that sell the host's goods; a bit for each
    std::map<Soul, std::vector<int>> buyers;  // who has paid for it
    std::vector<Soul> shelves;                // all that the host has had there in this scene
    std::map<EntityId, Soul> soul_of;
    std::map<u64, Soul> key_souls;
    std::vector<EntityId> enemies;
    std::vector<std::string> problems;
    std::vector<std::string> lines;  // of note()
    const char* speaks = "";         // whose log it is in this moment
    bool quiet_log = false;          // what the mod says is what the test wants

    Machine& host() { return *machines[0]; }
    Machine& at(int i) { return *machines[i]; }
    /// `alone`: what he does in the scene in which he is before.
    void join(int i, const std::function<void(World&)>& alone = {});
    /// Everybody plays.
    bool everybody_in() const;
    bool disconnecting(int i) const { return disconnects_[i] > 0; }
    /// Nothing gets through to him or from him for so long.
    void outage(int who, double seconds);
    /// From the middle of one frame to the middle of the next. So whatever a test does between two calls happens where the
    /// game's scripts run.
    void tick();
    void run(double seconds);
    /// Until `done`, at most so long. False: it did not happen.
    template <class F>
    bool until(double seconds, F&& done) {
        for (const double end = now + seconds; now < end;) {
            tick();
            if (done()) return true;
        }
        return false;
    }
    /// Nobody does anything, nothing goes wrong, everything arrives.
    void settle(double seconds = 5);
    void change_scene();
    /// Everybody can strip an enemy: the clothes that he has gripped become a real thing on the host's machine, and that is
    /// for him.
    void strip(int who, int hand);
    /// Enemies pick up what lies around, and drop what they have.
    void enemies_act(double chance);
    /// He scans it. True: he has paid.
    bool pay(int who, Thing);
    /// What the host has not heard of he can lose sight of: then the box is there twice, at who has paid and on its shelf.
    void doubt_payments();
    /// Each box of the host's is for sale there once, or one of them has paid for it, and no guest has one that nobody has paid for. `over`: nobody is with him any more.
    void check_goods(bool over);
    /// Those of the host that nobody has paid for, by what each says: his registry, and what stands there for himself.
    std::vector<Soul> for_sale();
    /// Of the i-th thing that every machine makes for itself in this level.
    u64 key(int i) const;

    /// A new thing in front of this player, in the ordinary way of the game.
    Thing make(int machine, u16 def);
    /// The thing with this soul on that machine, whatever stands for it.
    Thing thing(int machine, Soul);
    EntityId entity(Soul) const;

    static Pose body(PeerId p, double now);
    static Pose enemy(EntityId id, double now);

    // ---- what must hold
    void check_always();
    void check_registry();
    /// Everything that a machine knows about a soul, in one line.
    std::string look_at(int machine, Soul);
    void check_quiet();
    /// Adds a problem.
    void fail(const std::string& what);
    void note(const char* format, ...);
    /// Everything that is there, and of which the host has heard.
    std::vector<Soul> known_to_the_host();
    /// Whose it is when a world ends, by what the host has said last. Each machine can say that for itself, and all of them come to the same.
    struct Heir {
        int who = -1;
        bool on_him = false;  // in his hands or his slots, or on its way there: it goes along. Else it lies there, and stays in a level
    };
    Heir heir(const Machine&, const rep::Entity&) const;
    /// What goes along with him if everything ends now, and what does not because it is somebody else's.
    struct Share {
        std::map<Soul, EntityId> his;
        std::map<Soul, int> others;
    };
    Share share_of(Machine&) const;
    /// What stands in everybody's own scene is no question of whose it is.
    Share without_the_scenes_own(Share) const;
    void check_share(Machine&, const Share&);
    /// The host ends the session in this moment and plays on alone.
    void check_the_end();
    /// The same, and everybody else plays on alone too as soon as he hears of it.
    void close_the_game();
    /// When all have heard of it. In the hub each thing is there once, in a level the host has all that he had heard of, and nothing is lost.
    void check_what_is_left();
    /// The connection of this one is gone for good. All that was there is with somebody some seconds later. Only what they do not all agree about in that moment can be there twice.
    void lose_one_and_look(int who);
    bool ok() const { return problems.empty(); }
    std::string report() const;

    /// Longest time that something was not to be seen that had been seen before.
    double worst_gap = 0;
    /// Things that were taken for a part of something that turned out to be somebody else's, by mistake.
    int guessed_wrong = 0;
    /// So often somebody has gone, or the host has ended it, with a card in somebody's bag.
    int gone_with_a_card = 0;
    int stuck = 0;               // blades that are in something in a quiet moment

private:
    friend class Machine;
    void open_scene();
    /// A scene ends, or the session: what goes home, or belongs to nobody who is still there.
    void share_out();
    /// Somebody is going, or a scene is: what is his by anybody's word, or was a moment ago, can go with him.
    void doubt(int who, const char* why);
    std::map<Soul, int> told_of(const rep::Entity&) const;
    std::map<Soul, int> souls_of(Machine&, rep::Entity&) const;
    void before_he_hears(Machine&);
    /// What is in a thing, without what is joined to it: all that is an item for itself, and of that everybody knows whose it is.
    struct Inside {
        std::map<Soul, int> all;
        std::set<Soul> things;
    };
    static Inside inside(Machine&, const Object&);
    static Inside inside(const rep::Entity& told);
    void goes_as_told(const Inside& has, const Inside& told, const char* why);
    /// Of this player, or of anybody.
    void count_kept(int who);
    void finish_frame();
    void start_frame();
    void check_who_meets_what(Machine&);
    std::map<std::pair<int, Thing>, double> wrongly_met_since_;
    std::map<std::pair<int, EntityId>, double> unseen_since_;
    std::map<std::string, double> wrong_since_;
    std::string watched_[4];
    struct Seen {
        PeerId owner;
        rep::Epoch since = 0;  // the operation by which it became his; 0: he has made it
    };
    std::map<EntityId, Seen> owner_seen_[4];
    double disconnects_[4] = {};
    struct Outage {
        double since = 0, until = 0;
    };
    Outage outages_[4];
    std::map<Soul, double> handed_over_;
    std::map<EntityId, std::map<Soul, int>> left_to_[rep::kMaxPeers];  // by his whose it was then
    std::map<int, std::map<Soul, int>> travellers_;  // per scene that was left: who has taken it along
    bool closed_ = false;                   // the host has ended the session
    std::vector<Soul> known_at_the_end_;    // to him
    struct Clothes {
        double at;
        int who, hand, scene;
    };
    std::vector<Clothes> clothes_;
};

}  // namespace coop::items
