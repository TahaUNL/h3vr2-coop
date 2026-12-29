// A made-up game on up to four machines with the real registry and the core of this feature, and an account of every
// deed in it: on which machine it was heard, how often, when and where.
//
// Each machine makes the sounds that the real game would make there, through the same steps as the hooks. The account
// does not ask the core what should happen: it knows what players expect.
#pragma once

#include <array>
#include <cstdlib>
#include <functional>
#include <map>
#include <memory>
#include <set>

#include "base/log.hpp"
#include "game/applying.hpp"
#include "game/schema.hpp"
#include "game/sound/core.hpp"
#include "made_up_table.hpp"
#include "net/random.hpp"
#include "rep/memory_link.hpp"
#include "rep/replicator.hpp"
#include "testing.hpp"

namespace coop::sound {

inline constexpr double kFrame = 1.0 / 72;
inline constexpr double kForEver = 1e9;

inline constexpr rep::KindRules kKinds[] = {
    {.kind = game::kPlayer, .name = "player", .anyone_creates = true, .when_owner_leaves = rep::KindRules::Orphan::Despawn},
    {.kind = game::kItem, .name = "item", .anyone_creates = true, .claimable = true},
    {.kind = game::kEnemy, .name = "enemy"},
    {.kind = game::kProp, .name = "prop"},
};
enum : rep::FieldId { kPlace = 1, kHeldBy = 1, kTurns = 1 };

template <class T>
Bytes bytes_of(const T& t) {
    return {reinterpret_cast<const u8*>(&t), sizeof t};
}
template <class T>
T read_as(Bytes b) {
    T t{};
    if (b.size() == sizeof t) std::memcpy(&t, b.data(), sizeof t);
    return t;
}

enum class For : u8 { Everybody, TheMaker, TheOthers, Nobody };

struct Deed {
    std::string what;
    double time = 0;          // of the session
    Vec3 at;
    int maker = 0;
    For heard_by = For::Everybody;
    bool goes_on = false;
    double lasts = 0.3;
    /// Not everybody sees its thing at the same place: it was somewhere else a moment ago, or it is a player whom
    /// each sees by his own network.
    bool on_its_way = false;
    std::array<int, rep::kMaxPeers> heard{};
};

struct Account {
    std::vector<Deed> deeds;
    int elsewhere = 0;  // heard more than Rules::off away from where they were made
    double worst_delay = 0;

    int open(Deed d) {
        deeds.push_back(std::move(d));
        return int(deeds.size()) - 1;
    }
};

class Party;
class Machine;
Vec3 where_is(Machine&, rep::EntityId);

class Machine final : public rep::Listener, public Port {
public:
    Machine(Party& party, rep::PeerId id);

    /// This feature alone is switched off here, or on again. The game goes on.
    void switch_off();
    void switch_on();
    bool asleep() const { return asleep_; }

    // ---- one frame
    void frame(bool act);
    bool playing() const { return entered_ && registry->in_world(); }
    double session_time() const;

    // ---- what the game does on this machine
    enum Kind_ : u32 { kMyRig = 1, kThing, kFoe, kBody, kDesk, kWall, kPiece };
    static Object object(Kind_ kind, u32 id = 0) { return u64(kind) << 32 | id; }

    struct How {
        Object object = 0;
        Vec3 at;
        bool clash = false;
        double lasts = 0.3;
    };
    /// The hook of Audio.PlaySound. 0: swallowed.
    Voice make(int event, const How& how, int deed);
    Voice clash(int event, rep::EntityId thing, Object other, Vec3 at, int deed);
    void end(Voice);

    void act();
    void act_long();
    void act_guns();
    /// The same sound from the same thing was long enough ago to be another one.
    bool rested(int event, Object thing) {
        double& last = made_[{event, thing}];
        if (session_time() - last < kSameAgain + kFrame) return false;
        last = session_time();
        return true;
    }
    int deed(const char* what, Vec3 at, For who = For::Everybody, double lasts = 0.3, bool goes_on = false);

    rep::EntityId in_hand = rep::kNoEntity;
    double taken_at = 0;
    Voice horn = 0;
    void take(rep::EntityId);
    void let_go();
    void let_go_without_the_game();
    void fall(rep::EntityId, Vec3 ground, rep::EntityId target);
    /// It is used up, or goes into a bag, where nobody else sees it.
    void consume();
    Vec3 hand() const { return live_at(body) + Vec3{0.3f, 1.2f, 0.2f}; }
    Vec3 live_at(rep::EntityId e) const {
        const auto l = live_.find(e);
        return l != live_.end() ? l->second : Vec3{};
    }
    rep::EntityId body = rep::kNoEntity;

    /// Deeds of others that are to be heard on this machine right now because they go on.
    std::multiset<int> followed() const;
    /// My own that go on and that others can hear.
    std::multiset<int> going_on() const;

    // ---- rep::Listener
    void world_opened() override;
    void spawned(rep::Entity&) override;
    void despawned(rep::Entity& e) override { tracks_.erase(e.id); }
    void owner_changed(rep::Entity&, rep::PeerId before, Bytes) override;
    void state_changed(rep::Entity&, rep::FieldId) override;
    void streamed(rep::Entity& e, rep::FieldId) override { tracks_[e.id].push(e.stream_time(kPlace), read_as<Vec3>(e.stream(kPlace))); }
    void refused(std::span<rep::Entity* const>, Bytes) override;
    void event(rep::Entity*, rep::EventKind, Bytes, rep::PeerId, double) override;
    bool approve(rep::PeerId who, std::span<rep::Entity* const>, Bytes) override;
    void peer_left(rep::PeerId p) override {
        if (!asleep_) core.peer_left(p);
    }
    void peer_silent(rep::PeerId p, bool silent) override {
        if (!asleep_) core.peer_silent(p, silent);
    }

    // ---- Port
    rep::PeerId self() const override { return id; }
    double host_time() const override { return registry->host_time(); }
    double playback(rep::PeerId p) const override { return registry->playback(p).time; }
    bool in_world(rep::PeerId p) const override { return p == id ? playing() : registry->phase(p) == rep::PeerPhase::InWorld; }
    rep::PeerId owner(rep::EntityId e) const override {
        const rep::Entity* x = registry->find(e);
        return x ? x->owner : rep::kNoPeer;
    }
    bool is_player(rep::EntityId e) const override {
        const rep::Entity* x = registry->find(e);
        return x && x->kind == game::kPlayer;
    }
    bool send(rep::EventKind k, Bytes b, rep::Audience to, rep::Delivery how) override {
        sent_bytes += b.size();
        return registry->send_event(rep::kNoEntity, k, b, to, how);
    }
    Source what_is(Object) override;
    Nearby around(Vec3 at, float reach) override;
    bool ears(rep::PeerId p, Vec3& out) override {
        if (p != id) return false;
        out = live_at(body) + Vec3{0, 1.6f, 0};
        return body != rep::kNoEntity;
    }
    bool where(rep::EntityId, int part, Pose& out) override;
    bool where(rep::EntityId e, int part, Vec3& out) {
        Pose here;
        const bool there = where(e, part, here);
        out = here.p;
        return there;
    }
    bool known(const Event&) override { return true; }
    Voice play(const Sound&, int speaker, const Pose& at) override;
    bool cry(bool dying, Sound& out) override {
        out.event = made_up(kVoice);
        out.line = std::to_string(cries_);
        out.urgent = dying;
        return true;
    }
    void put(int speaker, const Pose& at) override { speakers_[size_t(speaker)] = at.p; }
    Life life(Voice) override;
    void turn(Voice, Dial, float) override {}
    void stop(Voice v) override { end(v); }
    void forget(Voice v) override { voices_.at(v).told_kind = false; }
    void running(const Table&, std::vector<std::pair<Made, Voice>>&) override;
    void raise_music() override {}
    Person person(rep::EntityId) override { return Person::Nobody; }
    bool of_a_shut_store(const Sound&) override { return false; }
    void hush(rep::EntityId) override {}

    const rep::PeerId id;
    std::unique_ptr<rep::MemoryLink> link;
    std::unique_ptr<rep::Replicator> registry;
    Core core;
    double entered_at = kForEver;
    double loading = 0.3;
    size_t sent_bytes = 0;
    int most_begun = 0, most_at_once = 0;  // sounds of others: in one frame, and sounding together

private:
    struct Ringing {
        int deed;
        bool native, goes_on, told_kind;
        double ends;
        bool stopped = false, stranded = false;
        int speaker = -1;
        Made made;  // native ones
    };
    void enter();
    void move(double dt);
    void write_places();
    void look_forward_to(double after, std::function<void()> what) { later_.push_back({session_time() + after, std::move(what)}); }
    const rep::Entity* find(rep::EntityId e) const { return registry->find(e); }
    std::vector<rep::EntityId> all(rep::Kind) const;
    std::vector<rep::EntityId> free_items() const;
    rep::EntityId some(const std::vector<rep::EntityId>& v) { return v.empty() ? rep::kNoEntity : v[size_t(random_.below(int(v.size())))]; }

    Party& party_;
    net::Random random_;
    bool entered_ = false, asleep_ = false;
    double ready_at_ = kForEver;
    std::map<rep::EntityId, Vec3> live_;                // what I move
    std::map<rep::EntityId, rep::Track<Vec3>> tracks_;  // what others move
    std::map<rep::EntityId, double> settling_;
    std::map<rep::EntityId, double> changed_;           // when it has last got another owner
    std::map<Voice, Ringing> voices_;
    std::map<std::pair<int, Object>, double> made_;
    std::array<Vec3, kSpeakers> speakers_{};
    Voice last_ = 0;
    float heading_ = 0;
    int begun_now_ = 0;
    int cries_ = 0;       // the deed of the cry that is just being told
    double cried_ = 0;
    struct Later {
        double at;
        std::function<void()> what;
    };
    std::vector<Later> later_;
    int frames_ = 0;
};

struct Rules {
    double busy = 1;        // how much the players do
    enum class Play : u8 { Everything, LongOnes, Guns } play = Play::Everything;
    int items = 14, enemies = 4;
    double off = 0.3;       // metres between where a sound was made and where it is heard; more is rare
};

class Party {
public:
    Party(int players, u64 seed, const rep::Way& way = {}, const Rules& rules = {}) : rules(rules), net(seed), seed(seed) {
        net.now = 100;
        for (rep::Way& w : net.way) w = way;
        machines[0] = std::make_unique<Machine>(*this, rep::kHost);
        machines[0]->frame(false);
        open_world();
        for (int p = 1; p < players; p++) join(p);
        run(2, false);
        each([](Machine& m) { REQUIRE(m.playing()); });
    }

    Machine& operator[](int p) { return *machines[size_t(p)]; }
    bool has(int p) const { return machines[size_t(p)] != nullptr; }
    Machine& join(int p) {
        machines[size_t(p)] = std::make_unique<Machine>(*this, rep::PeerId(p));
        return (*this)[p];
    }
    void leave(int p) {
        net.lose(rep::PeerId(p));
        machines[size_t(p)].reset();
        left_at[size_t(p)] = net.now;
    }
    void open_world();
    template <class F>
    void each(F&& f) {
        for (auto& m : machines)
            if (m) f(*m);
    }
    void run(double seconds, bool act) {
        for (const double end = net.now + seconds; net.now < end;) {
            net.now += kFrame;
            each([&](Machine& m) { m.frame(act); });
        }
    }

    struct Result {
        int deeds = 0, heard = 0, missing = 0, twice = 0, late = 0, limited = 0, repeated = 0;
        double kilobytes = 0;
    };
    /// Everything that was done between `from` and `to` by the clock of the session was heard as it should be. What was
    /// too late for the picture counts as missing.
    Result settle(double from, double to);
    /// Whatever goes on is heard by all, and nothing else.
    void compare_long_ones(const char* when);

    Rules rules;
    rep::MemoryNet net;
    u64 seed;
    Account account;
    std::array<std::unique_ptr<Machine>, rep::kMaxPeers> machines;
    std::array<double, rep::kMaxPeers> left_at{};
};

}  // namespace coop::sound
