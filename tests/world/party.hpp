// Two to four machines with the real registry and the core of this feature, each with its own copy of a made-up
// level, over the bad network. The part of the mod that changes scenes is made up too.
#pragma once

#include <memory>

#include "base/log.hpp"
#include "game/run/run_state.hpp"
#include "game/schema.hpp"
#include "game/world/core.hpp"
#include "made_up.hpp"
#include "memory_link.hpp"
#include "rep/record.hpp"

namespace world_test {

inline const rep::KindRules kKinds[] = {coop::run::kRunRules,
                                        {.kind = coop::game::kItem, .name = "item", .anyone_creates = true, .claimable = true},
                                        kPropRules,
                                        kCrateRules};

/// Warnings of the feature while a test runs; some of them must not come.
struct Warnings {
    static inline std::vector<std::string> lines;
    static void sink(log::Level level, const char* line) {
        if (level >= log::Level::Warn) lines.emplace_back(line);
        if (testing::option("log")) std::printf("      %s\n", line);
    }
    Warnings() {
        lines.clear();
        log::set_sink(sink);
    }
    ~Warnings() { log::set_sink(nullptr); }
    static int with(const char* part) {
        return int(std::count_if(lines.begin(), lines.end(), [&](const std::string& l) { return l.find(part) != std::string::npos; }));
    }
};

class Machine final : public rep::Listener {
public:
    Machine(Net& net, PeerId id, double clock) : net_(net), id(id), clock(clock), world(level) {
        registry = rep::Replicator::create(net.open(id, clock), *this, kKinds);
        level.alarm_hook = [this](bool has, Vec3 at) { return world.may_start_alarm(has, at); };
        level.doors_hook = [this](int i, Vending::Doors& out) { return !asleep && world.vending_doors(number(i), out); };
        level.bought_hook = [this](int i) { world.bought(number(i)); };
        level.came_hook = [this](int i) { world.came(number(i)); };
        level.upload_hook = [this](const std::vector<u16>& on_chips, const std::vector<u16>& new_for_me) {
            if (!asleep) world.uploaded(on_chips, new_for_me);
        };
        world.session_started(*registry);
    }

    bool host() const { return id == rep::kHost; }
    double now() const { return net_.now + clock; }

    /// Host: everybody goes to this level.
    void go_to(u32 seed, int rooms = 12) {
        std::array<u8, 8> where{};
        Writer w(where);
        w.u32(seed);
        w.u32(u32(rooms));
        registry->open_world(where);
        registry->spawn(coop::game::kRun, {});
    }

    void frame(double dt) {
        registry->receive(now());
        travel();
        if (!asleep && !world.level_ready()) out_at_ = net_.now + tube_time;
        screens();
        if (!asleep) world.update({now(), float(dt), black, steady_, out()});
        if (!entered_ && scene_ == wanted_ && wanted_ && (asleep || world.ready() || opens_without_list)) entered_ = registry->world_ready(wanted_);
        if (level.standing()) level.play(dt);
        if (on_late) on_late();
        if (!asleep) world.late({now(), float(dt), black, steady_, out()});
        registry->flush(now());
        if (level.standing()) level.end_of_frame();
    }

    /// The player is out of his tube.
    bool playing() const { return entered_ && registry->in_world() && scene_ == wanted_ && (asleep || world.level_ready()) && out(); }
    /// Everything that is under way here has come to its end.
    bool at_rest() const {
        return playing() && level.at_rest() && world.props().at_rest() && world.moved().at_rest() && world.stocks().at_rest() && registry->stats().requests_waiting == 0;
    }

    /// What the mod does when this feature has failed too often, and when it is given another chance. The game
    /// and the registry go on meanwhile. As long as the level stands the glue keeps what it has found in it.
    void switch_off() {
        world.session_ended(true);
        world.level_goes();
        asleep = true;
    }
    void switch_on() {
        asleep = false;
        world.session_started(*registry);
        world.world_opened();
        if (level.standing()) {
            const bool again = !found_.things.empty();
            if (!again) found_ = level.survey();  // it was off when the level was built
            world.level_stands(found_, hub, !hub, again);
        }
        world.resynced();
    }

    /// The mod sleeps, and only looks at the level that has just been built: Module::watch() of the glue.
    void watch() { found_ = level.survey(); }

    /// The items feature has made the object of this item here (again): a spinner with some plates. `down`: these are broken or
    /// have fallen already.
    void item_built(rep::EntityId item, int plates, const std::set<int>& down = {}, Class cls = Class::Breakable) {
        std::vector<Found> parts;
        std::vector<int> numbers;
        for (int i = 0; i < plates; i++) parts.push_back({cls, 0, name_hash("plate", u32(i)), {1, 1, float(i)}, {down.contains(i) ? 1u : 0u}});
        world.add_parts(item, parts, numbers);
        level.item_built(item, parts, numbers);
    }
    void item_gone(rep::EntityId item) {
        world.remove_parts(item);
        level.item_gone(item);
    }

    /// The game has gone on alone after it was thrown out, and gets back in, perhaps in another place. It loads the host's level again.
    /// The host: another game with others begins.
    void comes_back(PeerId place) {
        id = place;
        registry = rep::Replicator::create(net_.open(place, clock), *this, kKinds);
        if (!asleep) world.session_started(*registry);
        scene_ = wanted_ = 0;
        entered_ = steady_ = damaged = false;
    }
    /// Something in his registry is not what the host has said. The next digest finds it, and he gets everything anew.
    void damage() {
        registry->each(coop::game::kRun, [](rep::Entity& e) {
            const u8 wrong[] = {1, 2, 3};
            static_cast<rep::Record&>(e).fields.put(99, wrong);
        });
        damaged = true;
    }

    int number(int index) const { return level.number_of(index); }
    /// What the core and the registry of this machine think of a thing.
    void tell(int index) {
        const int n = number(index);
        if (n < 0 || n >= world.props().size()) return;
        const Props::Thing& t = world.props().thing(n);
        const rep::Entity* e = registry->find(t.entity);
        for (int v = 0; v < 2; v++) {
            const Props::Value& x = t.values[size_t(v)];
            Reader r(e ? e->state(value_field(v)) : Bytes{});
            const u64 said = r.varint();
            std::printf("      machine %d, value %d: object %llu, seen %llu, built %llu, truth %llu, registry %llu%s, asked %u, open %d, shared %d, there %d, there now %d\n", int(id), v,
                        static_cast<unsigned long long>(level.things[size_t(index)].v[size_t(v)]), static_cast<unsigned long long>(x.seen), static_cast<unsigned long long>(x.built),
                        static_cast<unsigned long long>(x.truth), static_cast<unsigned long long>(said), r.done() ? "" : " (nothing)", x.asked, x.open, x.shared, t.there, level.things[size_t(index)].there);
        }
    }
    u64 says(int index, int which = 0) const { return level.things[size_t(index)].v[size_t(which)]; }

    // ---- rep::Listener
    void world_opened() override {
        if (!asleep) world.world_opened();
        Reader r(registry->world_description());
        seed_ = r.u32();
        rooms_ = int(r.u32());
        wanted_ = registry->world();
        entered_ = steady_ = false;
        travel_at_ = net_.now + (punctual ? 1 : net_.chance()) * travel_time;
        opened++;
    }
    void spawned(rep::Entity& e) override {
        if (!asleep) world.spawned(e);
    }
    void despawned(rep::Entity& e) override {
        if (!asleep) world.despawned(e);
    }
    void owner_changed(rep::Entity& e, PeerId, Bytes) override {
        if (!asleep) world.owner_changed(e);
    }
    void state_changed(rep::Entity& e, rep::FieldId f) override {
        if (!asleep) world.state_changed(e, f);
    }
    void streamed(rep::Entity& e, rep::FieldId f) override {
        if (!asleep) world.streamed(e, f);
    }
    void event(rep::Entity*, rep::EventKind kind, Bytes bytes, PeerId from, double) override {
        if (((kind == coop::game::kPropose || kind == coop::game::kStockUse || kind == coop::game::kUploaded) && deaf) || asleep) {
            missed++;
            return;
        }
        if (on_event) on_event(kind, bytes, from);
        world.event(kind, bytes, from);
    }
    bool approve(PeerId who, std::span<rep::Entity* const> e, Bytes) override { return !asleep && world.approve(who, e); }
    void refused(std::span<rep::Entity* const> e, Bytes) override {
        if (!asleep) world.refused(e);
    }
    void resynced() override {
        resyncs++;
        if (!asleep) world.resynced();
    }
    void peer_left(PeerId p) override {
        if (!asleep) world.peer_left(p);
    }
    void peer_silent(PeerId p, bool silent) override {
        if (!asleep) world.peer_silent(p, silent);
    }
    void ended() override { over = true; }

private:
    Net& net_;

public:
    PeerId id;
    const double clock;
    MadeUp level;
    World world;
    std::unique_ptr<rep::Replicator> registry;
    std::function<void()> on_late;               // what the player does in this frame
    std::function<void(rep::EventKind, Bytes, PeerId)> on_event;
    std::function<void(MadeUp&)> after_build;    // the level is not quite like the host's
    double travel_time = 0.3;  // at most
    bool punctual = false;     // always as long as that
    double tube_time = 0.3;  // from the moment that everything is as at the host's
    bool black = false, deaf = false, over = false;
    bool asleep = false;              // the feature is switched off: nothing reaches it
    bool opens_without_list = false;  // host
    bool hub = false;
    bool stays_in_scene = false;      // the next world is played in the same scene, and it is not loaded again
    bool damaged = false;             // damage()
    int missed = 0, resyncs = 0, opened = 0;

private:
    /// The glue tells when a screen has come on.
    void screens() {
        std::set<int> now;
        for (int i : {level.stands_at, level.also_at})
            if (level.standing() && i >= 0 && level.things[size_t(i)].screen.on) now.insert(i);
        for (int i : now)
            if (!lit_.contains(i) && !asleep) world.woken(number(i));
        lit_ = std::move(now);
    }

    void travel() {
        if (scene_ == wanted_ || net_.now < travel_at_) return;
        if (!stays_in_scene || !level.standing()) {
            if (!asleep) world.level_goes();
            level.build(seed_, rooms_, host());
            if (after_build) after_build(level);
            found_ = asleep ? Survey{} : level.survey();
            if (!asleep) world.level_stands(found_, hub, !hub);
        }
        scene_ = wanted_;
        steady_ = true;
    }

    Survey found_;
    u32 seed_ = 0;
    int rooms_ = 0;
    rep::WorldId wanted_ = 0, scene_ = 0;
    std::set<int> lit_;  // the vending machines whose screens are on
    bool out() const { return host() || net_.now >= out_at_; }

    double travel_at_ = 0, out_at_ = 0;
    bool entered_ = false, steady_ = false;
};

class Party {
public:
    explicit Party(u32 seed, Quality quality = {}) : net(seed) {
        net.quality = quality;
        machines[0] = std::make_unique<Machine>(net, PeerId(0), 0.0);
    }

    Machine& host() { return *machines[0]; }
    Machine& at(int i) { return *machines[size_t(i)]; }
    bool has(int i) const { return machines[size_t(i)] != nullptr; }
    Machine& join(int i) {
        machines[size_t(i)] = std::make_unique<Machine>(net, PeerId(i), 100.0 * i + 0.123);
        return at(i);
    }
    void leave(int i) {
        net.close(PeerId(i));
        machines[size_t(i)].reset();
    }
    /// He has lost the session, and his game goes on.
    void throw_out(int i) {
        net.close(PeerId(i));
        if (!at(i).asleep) at(i).world.session_ended();
    }
    void comes_back(int i, int place) {
        if (place != i) machines[size_t(place)] = std::move(machines[size_t(i)]);
        at(place).comes_back(PeerId(place));
    }
    template <class F>
    void each(F&& f) {
        for (auto& m : machines)
            if (m) f(*m);
    }

    void frame() {
        net.now += kFrame;
        each([](Machine& m) { m.frame(kFrame); });
    }
    void run(double seconds) {
        for (int i = int(seconds / kFrame + 0.5); i > 0; i--) frame();
    }
    /// Runs until `done`, or for `most` seconds. False: it did not happen.
    template <class F>
    bool until(F&& done, double most = 20) {
        for (int i = int(most / kFrame); i > 0; i--) {
            if (done()) return true;
            frame();
        }
        return done();
    }
    bool everybody_plays(double most = 20) {
        return until(
            [&] {
                bool all = true;
                // In the host's world: just after he has gone on, the others do not know it yet.
                each([&](Machine& m) { all &= m.playing() && m.registry->world() == host().registry->world(); });
                return all;
            },
            most);
    }
    /// Nobody does anything any more: until nothing is under way anywhere.
    bool calm(double most = 30) {
        int still = 0;
        return until(
            [&] {
                bool all = net.in_flight() == 0;
                each([&](Machine& m) { all &= m.at_rest(); });
                still = all ? still + 1 : 0;
                return still > 60;
            },
            most);
    }

    /// Everybody's things say the same as the host's. The first differences are failures of the test.
    void compare(const char* when) {
        int shown = 0;
        each([&](Machine& m) {
            for (const std::string& p : m.level.problems) CHECK_MSG(false, "%s: machine %d: %s", when, int(m.id), p.c_str());
            if (m.host()) return;
            CHECK_MSG(m.registry->stats().resyncs == 0 || m.damaged, "%s: the registry of machine %d had to be repaired", when, int(m.id));
            for (size_t i = 0; i < m.level.things.size() && shown < 5; i++) {
                const Thing &a = host().level.things[i], &b = m.level.things[i];
                if (a.found.cls == Class::Crate) break;  // these have other places in the list
                // What a screen shows that is off nobody sees.
                const bool screens = a.found.cls != Class::VendingMachine || !a.screen.on || !b.screen.on || a.v == b.v;
                const bool same = (a.found.cls == Class::VendingMachine || a.v == b.v) && screens && a.there == b.there && a.metal == b.metal && std::fabs(a.where - b.where) < 0.004f &&
                                  a.lid.open == b.lid.open && a.tray.open == b.tray.open;
                if (same) continue;
                shown++;
                CHECK_MSG(false, "%s: machine %d: %s %d is %llu %llu %s at %.3f, at the host %llu %llu %s at %.3f", when, int(m.id),
                          rules_of(b.found.cls).name, int(i), static_cast<unsigned long long>(b.v[0]), static_cast<unsigned long long>(b.v[1]),
                          b.there ? "there" : "gone", double(b.where), static_cast<unsigned long long>(a.v[0]), static_cast<unsigned long long>(a.v[1]),
                          a.there ? "there" : "gone", double(a.where));
                each([&](Machine& all) { all.tell(int(i)); });
            }
            compare_crates(m, when);
            if (m.hub) return;
            const Units &a = host().level.till, &b = m.level.till;
            CHECK_MSG(a == b, "%s: machine %d has %d meat, %d metal, %d mustard, the host %d, %d, %d", when, int(m.id), b.meat, b.metal, b.mustard, a.meat, a.metal, a.mustard);
        });
    }

    static constexpr double kFrame = 1.0 / 72;
    Net net;
    std::array<std::unique_ptr<Machine>, size_t(rep::kMaxPeers)> machines;

private:
    void compare_crates(Machine& m, const char* when) {
        size_t here = 0, there = 0;
        for (const Moved::Handle& h : m.world.moved().handles())
            if (h.crate) {
                here++;
                const Moved::Handle* own = nullptr;
                for (const Moved::Handle& o : host().world.moved().handles())
                    if (o.entity == h.entity) own = &o;
                if (!own) {
                    CHECK_MSG(false, "%s: machine %d has a crate that the host does not have", when, int(m.id));
                    continue;
                }
                const Thing &a = host().level.numbered(own->number), &b = m.level.numbered(h.number);
                // Each of them can have been pushed by 0.03 without anybody saying so.
                CHECK_MSG(std::fabs(a.where - b.where) < 0.062f && a.latches == b.latches, "%s: machine %d: lid %d at %.3f latches %d, at the host %.3f latches %d", when,
                          int(m.id), h.number, double(b.where), int(b.latches), double(a.where), int(a.latches));
            }
        for (const Moved::Handle& o : host().world.moved().handles()) there += o.crate;
        CHECK_MSG(here == there, "%s: machine %d has %d crates, the host %d", when, int(m.id), int(here), int(there));
    }
};

/// A host and `guests` others in the same level, everybody out of his tube.
struct Played : Warnings, Party {
    explicit Played(int guests = 2, Quality quality = {.latency = 0.04, .jitter = 0.01}, u32 seed = 7) : Party(seed, quality) {
        host().go_to(seed);
        for (int i = 1; i <= guests; i++) join(i);
        REQUIRE(everybody_plays());
        REQUIRE(calm());
        each([](Machine& m) {
            m.level.applies = 0;
            for (Thing& t : m.level.things) t.made = {};
        });
    }
    /// The first thing of a class for which `f` is true.
    template <class F>
    int first(Class c, F&& f) {
        for (int i : host().level.all(c))
            if (f(host().level.things[size_t(i)])) return i;
        REQUIRE_MSG(false, "the level has no such %s", rules_of(c).name);
        return -1;
    }
    int free_door() {  // closes by itself, not locked
        return first(Class::Door, [](const Thing& t) { return t.close_after > 0 && !t.v[door::kLocked]; });
    }
    int locked_door() {
        return first(Class::Door, [](const Thing& t) { return t.v[door::kLocked] != 0; });
    }
    int heavy_door() {  // stays as it is
        return first(Class::Door, [](const Thing& t) { return t.close_after == 0; });
    }
    int slot_of(int door) {
        return first(Class::CardSlot, [&](const Thing& t) { return t.door == door; });
    }
    /// The player on this machine stands in front of it: his machine looks at it in every frame.
    MadeUp& near(int machine, int thing) {
        MadeUp& level = at(machine).level;
        level.head_at = level.things[size_t(thing)].found.at;
        run(0.3);
        return level;
    }
    void near_frame(int machine, int thing) {
        at(machine).level.head_at = at(machine).level.things[size_t(thing)].found.at;
        frame();
    }
    bool everybody_says(int thing, u64 value, int which = 0) {
        bool all = true;
        each([&](Machine& m) { all &= m.says(thing, which) == value; });
        return all;
    }
    int made(int machine, int thing, int which = 0) { return at(machine).level.things[size_t(thing)].made[size_t(which)]; }
    void still_as_the_host(const char* when) {
        CHECK_MSG(calm(), "%s: something is under way for ever", when);
        compare(when);
    }
};

}  // namespace world_test
