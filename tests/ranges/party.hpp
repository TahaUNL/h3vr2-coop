// One to four machines with the real registry and the core of this feature, each with its own copy of a range, over a bad
// network. The parts of the mod that change scenes and keep the entity of the run are made up too.
#pragma once

#include <functional>
#include <memory>
#include <set>

#include "base/log.hpp"
#include "game/schema.hpp"
#include "made_up_range.hpp"
#include "rep/memory_link.hpp"

namespace range_test {

inline constexpr rep::KindRules kKinds[] = {{.kind = game::kRun, .name = "run"}};

/// Warnings of the feature while a test runs. None are expected, unless a test asks for them.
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
};

class Machine final : public rep::Listener {
public:
    Machine(rep::MemoryNet& net, int number) : number(number), range(number), core(range), net_(net), clock_(100.0 * number + 0.25) { range.core = &core; }

    const int number;
    Range range;
    Core core;
    std::unique_ptr<rep::MemoryLink> link;
    std::unique_ptr<rep::Replicator> registry;
    std::function<void()> plays;  // what the player does in this frame
    std::function<void(Range&)> furnish;  // other targets than those of the made-up scene (lab/ranges)
    double travel_time = 0.4;
    bool with_his_things = false;  // the game loads every scene anew, also the one that he is in, and he takes along what he has on him
    bool frozen = false;          // the headset is off
    bool asleep = false;          // this feature is switched off here
    bool deaf = false;            // it hears nothing of what the others do to targets
    int heard_from_guests = 0, resyncs = 0;

    bool host() const { return number == 0; }
    double now() const { return net_.now + clock_; }

    void open_session() { begin(net_.host()); }
    /// He opens a game of his own where he stands, in another net than that of his last host.
    void open_his_own(rep::MemoryNet& net) {
        begin(net.host());
        go_to(range.scene(), true);
    }
    void join() { begin(net_.join(rep::PeerId(number))); }
    void leave() {
        if (!registry) return;
        if (!host()) net_.lose(rep::PeerId(number));
        registry->receive(now());
        if (asleep) switch_on();
        core.session_ended();
        registry.reset();
        link.reset();
        on_the_way_ = false;
    }
    /// Everybody goes there. `stay`: the scene stands here already, a session begins in it. `board`: the entity of the
    /// run is there at once.
    void go_to(Scene scene, bool stay = false, bool board = true) {
        if (!stay) leaves();
        if (!stay && !with_his_things) scene_goes();
        const std::array<u8, 1> where{u8(scene)};
        registry->open_world(where);
        if (board) registry->spawn(game::kRun, {});
        travel_to(scene, stay);
    }
    /// This feature stops here, and nothing else: the player has done it, or it has failed too often. The game and the registry go on.
    void switch_off() {
        range.in_one_go = true;
        core.session_ended(true);
        range.in_one_go = false;
        core.scene_gone();
        range.core = nullptr;
        asleep = true;
    }
    void switch_on() {
        asleep = false;
        range.core = &core;
        core.session_started(*registry);
        core.world_opened();
        if (range.scene() != Scene::None) core.scene_stands(range.survey());
        core.resynced();
    }
    template <class F>
    void off_and_on(F&& between) {
        switch_off();
        between();
        switch_on();
    }
    /// The host, as in the game: the next world is open, and his old scene still stands until it is dark.
    void sets_out_for(Scene scene) {
        const std::array<u8, 1> where{u8(scene)};
        range.is_left = true;
        registry->open_world(where);
        registry->spawn(game::kRun, {});
        travel_to(scene, false);
    }
    /// Without a session.
    void alone_in(Scene scene) {
        scene_goes();
        arrive(scene);
    }

    void frame(double dt) {
        if (frozen) return;
        if (registry) registry->receive(now());
        travel();
        if (!asleep) core.update(now());
        range.play(dt);
        if (plays) plays();
        if (!asleep) core.late(now());
        if (registry) registry->flush(now());
    }

    bool playing() const { return registry && registry->in_world() && !on_the_way_ && range.scene() == wanted_; }
    bool at_rest() const { return !registry || (playing() && (asleep || core.at_rest())); }

    // ---- rep::Listener
    void world_opened() override {
        if (!asleep) core.world_opened();
        if (host()) return;
        const Bytes where = registry->world_description();
        const Scene scene = Scene(where[0]);
        const bool stay = range.scene() == scene && !with_his_things;
        if (!stay) leaves();
        travel_to(scene, stay);
    }
    void spawned(rep::Entity& e) override {
        if (!asleep) core.spawned(e);
    }
    void state_changed(rep::Entity& e, rep::FieldId f) override {
        if (!asleep) core.state_changed(e, f);
    }
    void resynced() override {
        resyncs++;
        if (!asleep) core.resynced();
    }
    void event(rep::Entity*, rep::EventKind kind, Bytes bytes, rep::PeerId from, double) override {
        CHECK_EQ(int(kind), int(game::kTargetHit));
        heard_from_guests += host();
        if (!deaf && !asleep) core.event(bytes, from);
    }

private:
    void begin(std::unique_ptr<rep::MemoryLink> l) {
        link = std::move(l);
        link->clock_offset = clock_;
        registry = rep::Replicator::create(*link, *this, kKinds);
        core.session_started(*registry);
    }
    /// The game is about to load another scene.
    void leaves() {
        if (asleep || range.scene() == Scene::None) return;
        range.in_one_go = true;
        core.before_leaving_scene();
        range.in_one_go = false;
    }
    void travel_to(Scene scene, bool stay) {
        wanted_ = scene;
        on_the_way_ = true;
        anew_ = !stay;
        arrives_ = net_.now + (stay ? 0.05 : travel_time);
    }
    void travel() {
        if (!on_the_way_ || net_.now < arrives_) return;
        if (range.scene() != wanted_ || (with_his_things && anew_)) {
            // Lent or not: what the game writes down while the next scene is loading is on him there.
            const Range::State along = with_his_things ? range.write_down() : Range::State{};
            scene_goes();
            arrive(wanted_);
            range.restore(along);
            anew_ = false;
        }
        on_the_way_ = !registry->world_ready(registry->world());
    }
    void scene_goes() {
        if (range.scene() == Scene::None) return;
        if (!asleep) core.scene_gone();
        range.clear();
    }
    void arrive(Scene scene) {
        range.build(scene);
        if (furnish) furnish(range);
        if (!asleep) core.scene_stands(range.survey());
    }

    rep::MemoryNet& net_;
    const double clock_;
    Scene wanted_ = Scene::None;
    bool on_the_way_ = false, anew_ = false;
    double arrives_ = 0;
};

class Party : public Warnings {
public:
    explicit Party(int count, u64 seed = 5, rep::Way way = {.latency = 0.03, .jitter = 0.01}) : net(seed), random(seed ^ 0xBEEF) {
        for (rep::Way& w : net.way) w = way;
        for (int i = 0; i < count; i++) machines.push_back(std::make_unique<Machine>(net, i));
    }
    /// A session in this scene, with everybody there.
    static Party& open(Party& p, Scene scene) {
        p[0].open_session();
        for (int i = 1; i < p.count(); i++) p[i].join();
        p[0].go_to(scene);
        REQUIRE(p.everybody_plays());
        return p;
    }

    static constexpr double kFrame = 1.0 / 72;
    rep::MemoryNet net;
    net::Random random;
    std::vector<std::unique_ptr<Machine>> machines;

    Machine& operator[](int i) { return *machines[size_t(i)]; }
    Range& at(int i) { return machines[size_t(i)]->range; }
    int count() const { return int(machines.size()); }

    void frame() {
        net.now += kFrame;
        for (auto& m : machines) m->frame(kFrame);
    }
    void run(double seconds) {
        for (int i = int(seconds / kFrame + 0.5); i > 0; i--) frame();
    }
    template <class F>
    bool until(F&& done, double most = 10) {
        for (int i = int(most / kFrame); i > 0; i--) {
            if (done()) return true;
            frame();
        }
        return done();
    }
    bool everybody_plays() {
        return until([&] { return std::all_of(machines.begin(), machines.end(), [](const auto& m) { return !m->registry || m->playing(); }); });
    }
    /// Nobody does anything any more: until nothing is under way, and for so long that everybody has heard of it.
    bool calm() {
        int still = 0;
        return until(
            [&] {
                const bool all = std::all_of(machines.begin(), machines.end(), [](const auto& m) { return m->at_rest(); });
                still = all ? still + 1 : 0;
                return still > 100;
            },
            40);
    }

    /// The registry of everybody says that all targets are as the scene was made.
    bool board_is_empty() {
        bool empty = true;
        for (auto& m : machines)
            if (m->registry)
                m->registry->each(game::kRun, [&](rep::Entity& e) {
                    for (int i = 0; i < kMostTargets; i++) empty &= e.state(rep::FieldId(kTargetField + i)).empty();
                });
        return empty;
    }

    /// Everybody who is in the session sees what the host sees.
    void same_as_the_host(const char* when) {
        CHECK_MSG(calm(), "%s: something is under way for ever", when);
        for (auto& m : machines) {
            for (const std::string& p : m->range.problems) CHECK_MSG(false, "%s: machine %d: %s", when, m->number, p.c_str());
            CHECK_MSG(m->resyncs == 0, "%s: the registry of machine %d had to be repaired", when, m->number);
            if (m->host() || !m->registry) continue;
            for (int i = 0; i < int(at(0).targets.size()); i++) {
                const Look a = at(0).look_of(i), b = m->range.look_of(i);
                CHECK_MSG(a == b, "%s: machine %d: target %d is at %d with %d holes, at the host %d with %d", when, m->number, i, int(b.place), int(b.count),
                          int(a.place), int(a.count));
            }
        }
        for (const std::string& line : lines) CHECK_MSG(false, "%s: %s", when, line.c_str());
    }
};

/// What somebody has on him and in his hands, by name.
inline std::multiset<std::string> on_him(const Range& r) {
    std::multiset<std::string> all;
    for (const auto& [id, t] : r.things)
        if (t.carried && !t.taken) all.insert(t.name + (t.in_hand ? " (hand)" : ""));
    return all;
}
inline void dress(Range& r, bool armed = true, bool knife = true) {
    if (armed) r.add_thing({.carried = true, .name = "own gun"});
    r.add_thing({.carried = true, .gun = false, .name = "bandage"});
    if (knife) r.add_thing({.carried = true, .gun = false, .in_hand = true, .name = "knife"});
}

/// Machine i has the host's course as he has it.
inline void same_course(const Range& host, const Range& b, const char* when, int i) {
    CHECK_MSG(b.stood.plan == host.stood.plan && b.stood.barrier == host.stood.barrier, "%s: machine %d has another course, or another barrier", when, i);
    for (size_t n = 0; b.stood.plan == host.stood.plan && n < host.stood.marks.size(); n++) {
        const Range::Mark &x = host.stood.marks[n], &y = b.stood.marks[n];
        CHECK_MSG(x.best == y.best && x.down == y.down && (x.cls != Class::Forbidden || x.struck == y.struck), "%s: machine %d: target %d of the course differs", when, i, int(n));
    }
}

/// A party that stands in a scene.
struct In : Party {
    In(Scene scene, int count = 3, rep::Way way = {.latency = 0.03, .jitter = 0.01}, u64 seed = 5) : Party(count, seed, way) { open(*this, scene); }
};

}  // namespace range_test
