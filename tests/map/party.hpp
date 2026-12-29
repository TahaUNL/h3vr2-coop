// One to four machines with the real registry and the core of this feature, each with its own copy of a level, over a bad network. The parts of the mod that
// change scenes, build levels and keep the entity of the run are made up.
#pragma once

#include <algorithm>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/hash.hpp"
#include "base/log.hpp"
#include "game/map/explored.hpp"
#include "game/schema.hpp"
#include "rep/memory_link.hpp"
#include "rep/replicator.hpp"
#include "testing.hpp"

namespace map_test {

using namespace coop;
namespace game = coop::game;  // the lab has the game's own namespace of this name too
using coop::map::Bits;
using coop::map::Explored;
using coop::map::Level;

inline constexpr rep::KindRules kKinds[] = {{.kind = game::kRun, .name = "run", .max_info = 0, .max_state = 2048}};

inline std::vector<std::string> g_warnings;
/// Warnings of the feature while a test runs. None are expected, unless a test asks for them.
struct Warnings {
    static void sink(log::Level level, const char* line) {
        if (level >= log::Level::Warn) g_warnings.emplace_back(line);
        if (testing::option("log")) std::printf("      %s\n", line);
    }
    Warnings() {
        g_warnings.clear();
        log::set_sink(sink);
    }
    ~Warnings() {
        CHECK_MSG(g_warnings.empty(), "%s", g_warnings.front().c_str());
        log::set_sink(nullptr);
    }
};

/// Which level the host has set out for.
struct Where {
    u64 run = 0;
    coop::run::Stage stage;
    i32 seed = 0;
    friend bool operator==(const Where&, const Where&) = default;
};
/// What stands in the description of a world.
struct World {
    Where to;
    coop::run::LevelId ended;  // the level that is over; run 0: none
    std::vector<u8> explored;  // what was open in it
};
inline std::vector<u8> encode(const World& w) {
    std::vector<u8> bytes(sizeof w.to + sizeof w.ended);
    std::memcpy(bytes.data(), &w.to, sizeof w.to);
    std::memcpy(bytes.data() + sizeof w.to, &w.ended, sizeof w.ended);
    bytes.insert(bytes.end(), w.explored.begin(), w.explored.end());
    return bytes;
}
inline World decode(Bytes bytes) {
    World w;
    std::memcpy(&w.to, bytes.data(), sizeof w.to);
    std::memcpy(&w.ended, bytes.data() + sizeof w.to, sizeof w.ended);
    w.explored.assign(bytes.begin() + sizeof w.to + sizeof w.ended, bytes.end());
    return w;
}
inline int places_of(i32 seed) { return 60 + int(mix64(u64(u32(seed))) % 200); }

/// What the game has of one level, on one machine. It opens by itself the place that its player comes to (Facility.Update).
class Book final : public map::LevelPort {
public:
    int size = 0;
    int at = -1;        // where his head is
    bool out = false;   // of his tube
    bool may = true;    // the hook lets the game do it: he lives and has been put to his place
    bool record = false;
    Bits open_, walked;  // walked: by himself, whatever the mod does
    int opened = 0, sums = 0;  // calls of open(); how often the percentage was reckoned
    int fails = 0;             // so many times it throws in open()

    void build(int places) {
        *this = {};
        size = places;
    }
    /// The scripts of the game in one frame.
    void play() {
        if (!out || !size) return;
        record = true;
        if (at == was_) return;
        if (at >= 0 && may && !open_.has(at)) open_.add(at), walked.add(at), sums++;
        was_ = may ? at : -2;
    }

    bool has_record() override { return record; }
    bool moved() override { return std::exchange(asked_, was_) != was_; }
    void read(Bits& bits) override {
        REQUIRE(record);
        bits = open_;
    }
    void open(const Bits& these) override {
        if (fails > 0) throw fails--;
        CHECK_MSG(record, "something is opened before there is a record");
        CHECK(these.any());
        CHECK_MSG(!(these - open_ != these), "a place is opened that is open");
        open_ |= these;
        opened++, sums++;
    }

private:
    int was_ = -1, asked_ = -3;
};

class Machine final : public rep::Listener {
public:
    Machine(rep::MemoryNet& net, int number) : number(number), clock_(100.0 * number + 0.25), net_(net) {}

    const int number;
    Book book;
    Explored core{book};
    std::unique_ptr<rep::MemoryLink> link;
    std::unique_ptr<rep::Replicator> registry;

    double loads = 0.4, in_the_tube = 0.3;  // seconds
    bool builds_another = false;            // his game makes another level of the same seed
    std::function<Level()> level_is;        // its plan and size, when they are those of a real one (lab/map)
    bool frozen = false;                    // the headset is off
    bool off = false;                       // this feature is switched off here
    bool stays_in = false;                  // nobody lets him out of his tube
    bool scene_off = false;                 // the feature "scene" has stopped here: nobody can say which world the level belongs to
    int heard = 0, resyncs = 0;             // messages of guests, on the host
    int on = 1;                             // direction of a walk
    int failures = 0;                       // caught by the guard of the mod
    struct Results {
        coop::run::LevelId level;
        Bits open;
    };
    std::optional<Results> results;  // of the last level through whose end he has gone: what was open in his game then

    bool host() const { return link && link->self() == rep::kHost; }
    double now() const { return net_.now + clock_; }

    void open_session() { begin(net_.host(), true); }
    void join() { begin(net_.join(rep::PeerId(number)), false); }
    /// The connection is gone, or the session is over. He stands where he stood.
    void lose() {
        if (!registry) return;
        if (!host()) net_.lose(rep::PeerId(number));
        registry->receive(now());
        if (!off) core.stop(false);
        registry.reset();
        link.reset();
        on_the_way_ = false;
    }
    /// The host sets out. `stay`: the level that stands here is the one, and only the world is new.
    void go_to(const Where& where, bool stay = false) {
        open_world({where, stay ? coop::run::LevelId{} : level_here(), stay || off ? std::vector<u8>{} : core.at_the_end()});
        if (stay) world_here_ = registry->world_ready(registry->world()) ? registry->world() : 0;
        else depart(where);
    }
    void switch_off() {
        core.stop(true);
        off = true;
    }
    void switch_on() {
        off = false;
        if (!registry) return;
        core.begin(*registry, host());
        core.world_opened();
        core.repaired();
    }

    void frame(double dt) {
        if (frozen) return;
        const bool was_out = book.record;
        if (registry) registry->receive(now());
        travel(dt);
        if (!off) guarded([&] { core.update(now(), visit_, here(), shared() ? says() : rep::kNoEntity); });
        book.play();
        if (!off) guarded([&] { core.late(); });
        if (registry) registry->flush(now());
        if (was_out) go_through_the_end();  // the tube has let him go
    }

    /// He has come out in the host's level, and the world is open for him.
    bool plays() const { return registry && registry->in_world() && !on_the_way_ && book.record && world_here_ == registry->world(); }
    const Where& stands_in() const { return here_; }
    u32 plan() const { return plan_; }
    Bytes field() const {
        const rep::Entity* e = registry->find(says());
        return e ? e->state(game::run_state::kOpen) : Bytes{};
    }
    rep::EntityId says() const {
        rep::EntityId id = rep::kNoEntity;
        if (registry && registry->in_world()) registry->each(game::kRun, [&](rep::Entity& e) { id = e.id; });
        return id;
    }
    u32 visit() const { return visit_; }
    coop::run::LevelId level_here() const { return {here_.run, here_.stage}; }
    /// The level that stands here. Null: it is not made yet, or it is his alone.
    const Level* here() {
        if (!book.size || !here_.run) return nullptr;
        level_ = {here_.run, here_.stage, plan_, book.size};
        return &level_;
    }
    /// It is that of the registry's world.
    bool shared() const { return registry && registry->in_world() && !on_the_way_ && !scene_off && book.size && world_here_ == registry->world() && says() != rep::kNoEntity; }

    // ---- rep::Listener
    void world_opened() override {
        if (!off) core.world_opened();
        if (host()) return;
        world_here_ = 0;
        const World w = decode(registry->world_description());
        if (!off) guarded([&] { core.ended(w.ended, w.explored); });
        // Everybody goes through the end of a level by himself, also who was only just coming.
        const bool his = w.ended.run && w.ended == (on_the_way_ ? coop::run::LevelId{to_.run, to_.stage} : level_here());
        if (his) after_the_end_ = w.to;
        else after_the_end_.reset(), depart(w.to);
        go_through_the_end();  // in this very moment, if the run is lost
    }
    void spawned(rep::Entity&) override {
        if (!off) core.changed();
    }
    void state_changed(rep::Entity&, rep::FieldId f) override {
        if (f == game::run_state::kOpen && !off) core.changed();
    }
    void resynced() override {
        resyncs++;
        if (!off) core.repaired();
    }
    void event(rep::Entity*, rep::EventKind kind, Bytes bytes, rep::PeerId from, double) override {
        CHECK_EQ(int(kind), int(game::kOpened));
        heard++;
        if (!off) core.heard(bytes, from);
    }

private:
    void begin(std::unique_ptr<rep::MemoryLink> l, bool host) {
        link = std::move(l);
        link->clock_offset = clock_;
        registry = rep::Replicator::create(*link, *this, kKinds);
        if (!off) core.begin(*registry, host);
    }
    void open_world(const World& w) {
        world_here_ = 0;
        registry->open_world(encode(w));
        registry->spawn(game::kRun, {});
    }
    template <class F>
    void guarded(F&& f) {
        try {
            f();
        } catch (int) {
            failures++;
        }
    }
    /// His game reckons his results, as soon as he is there.
    void go_through_the_end() {
        if (!after_the_end_ || on_the_way_ || !book.record) return;
        results = {level_here(), book.open_};
        depart(*std::exchange(after_the_end_, std::nullopt));
    }
    void depart(const Where& where) {
        to_ = where;
        on_the_way_ = true;
        left_ = loads;
    }
    void travel(double dt) {
        if (on_the_way_) {
            if ((left_ -= dt) > 0) return;
            on_the_way_ = false;
            visit_++;
            here_ = to_;
            const Level made = level_is ? level_is() : Level{.plan = u32(mix64(u64(u32(here_.seed)) + (builds_another ? 1 : 0))), .size = places_of(here_.seed)};
            book.build(made.size);
            plan_ = made.plan;
            world_here_ = registry && !after_the_end_ && registry->world_ready(registry->world()) ? registry->world() : 0;
            left_ = in_the_tube;
        } else if (book.size && !book.out && !stays_in && (left_ -= dt) <= 0) {
            book.out = true;
            book.at = 0;  // the start room
        }
    }

    const double clock_;
    rep::MemoryNet& net_;
    Where here_, to_;
    std::optional<Where> after_the_end_;
    Level level_;
    u32 plan_ = 0, visit_ = 0;
    rep::WorldId world_here_ = 0;
    bool on_the_way_ = false;
    double left_ = 0;
};

inline constexpr rep::Way kHome{.latency = 0.02, .jitter = 0.01};
inline constexpr rep::Way kFarAway{.latency = 0.12, .jitter = 0.03, .loss = 0.05};

struct Party : Warnings {
    explicit Party(int count, rep::Way way = kHome, u64 seed = 5) : net(seed), random(seed ^ 0xBEEF) {
        for (rep::Way& w : net.way) w = way;
        for (int i = 0; i < count; i++) machines.push_back(std::make_unique<Machine>(net, i));
    }
    ~Party() {
        for (auto& m : machines) CHECK_MSG(m->resyncs == expected_resyncs, "the registry of machine %d had to be repaired", m->number);
    }
    Machine& operator[](int i) { return *machines[size_t(i)]; }
    Book& at(int i) { return machines[size_t(i)]->book; }
    int count() const { return int(machines.size()); }

    static constexpr double kFrame = 1.0 / 72;
    rep::MemoryNet net;
    net::Random random;
    std::vector<std::unique_ptr<Machine>> machines;
    int expected_resyncs = 0;
    std::function<void()> each_frame;

    void frame() {
        net.now += kFrame;
        for (auto& m : machines) m->frame(kFrame);
        if (each_frame) each_frame();
    }
    void run(double seconds) {
        for (int i = int(seconds / kFrame + 0.5); i > 0; i--) frame();
    }
    template <class F>
    bool until(F&& done, double most = 20) {
        for (int i = int(most / kFrame); i > 0 && !done(); i--) frame();
        return done();
    }
    bool everybody_plays() {
        return until([&] { return std::all_of(machines.begin(), machines.end(), [](const auto& m) { return !m->registry || m->plays(); }); });
    }

    /// Goes to a place and looks at it.
    void walk(int who, int place) {
        at(who).at = place;
        frame();
    }
    /// Everybody goes his own way through the level, from one place to the next or back.
    void walk_about(double seconds) {
        for (int i = int(seconds / kFrame); i > 0; i--) {
            for (auto& m : machines) {
                Book& b = m->book;
                if (!b.out || m->frozen || !random.chance(0.05)) continue;
                if (random.chance(0.1)) m->on = -m->on;
                b.at = std::clamp(b.at + m->on * (1 + random.below(3)), 0, b.size - 1);
            }
            frame();
        }
    }

    /// Nobody goes anywhere any more: all who play together have the same.
    void same(const char* when, bool everything_walked = true) {
        run(6);
        Bits all;
        for (auto& m : machines)
            if (m->registry) all |= m->book.walked;
        for (auto& m : machines) {
            if (!m->registry) continue;
            CHECK_MSG(m->book.open_ == at(0).open_, "%s: machine %d has %d places open, the host %d", when, m->number, m->book.open_.count(), at(0).open_.count());
            if (everything_walked) CHECK_MSG(m->book.open_ == all, "%s: machine %d has %d places open, and %d were walked", when, m->number, m->book.open_.count(), all.count());
        }
    }
};

inline constexpr Where kFirst{77, {0, 0}, 11}, kSecond{77, {0, 1}, 12};

/// A party that stands in a level, everybody at the place where he has come out.
struct In : Party {
    explicit In(int count, rep::Way way = kHome, u64 seed = 5, const Where& where = kFirst) : Party(count, way, seed) {
        (*this)[0].open_session();
        for (int i = 1; i < count; i++) (*this)[i].join();
        (*this)[0].go_to(where);
        REQUIRE(everybody_plays());
        run(0.5);
    }
};

}  // namespace map_test
