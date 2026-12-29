// A few machines around a MemoryNet. Each writes down in words what its registry tells it.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <compare>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

#include "base/log.hpp"
#include "memory_link.hpp"
#include "rep/replicator.hpp"
#include "testing.hpp"

namespace coop::rep {

/// Warnings and errors that the registries of this thread have logged. "--log all" prints everything.
inline thread_local std::vector<std::string> complaints;
inline const bool log_is_caught = [] {
    log::set_sink([](log::Level level, const char* line) {
        if (testing::option("log")) std::printf("        %s\n", line);
        if (level >= log::Level::Warn) complaints.push_back(line);
    });
    return true;
}();

inline constexpr Kind kThing = 1, kBody = 2, kFixture = 3, kShell = 4;
inline constexpr KindRules kRules[] = {
    {.kind = kThing, .name = "thing", .anyone_creates = true, .claimable = true},
    {.kind = kBody, .name = "body", .anyone_creates = true, .when_owner_leaves = KindRules::Orphan::Despawn},
    {.kind = kFixture, .name = "fixture", .claimable = true, .max_info = 8, .max_state = 4},
    {.kind = kShell, .name = "shell", .anyone_creates = true, .spawns_per_second = 10},
};

inline Bytes bytes(std::string_view s) { return {reinterpret_cast<const u8*>(s.data()), s.size()}; }
inline std::string text(Bytes b) { return {reinterpret_cast<const char*>(b.data()), b.size()}; }

class Machine final : public Listener {
public:
    Machine(MemoryNet& net, PeerId id, std::span<const KindRules> rules = kRules)
        : link(id == kHost ? net.host() : net.join(id)), rep(Replicator::create(*link, *this, rules)), net_(net) {}

    std::unique_ptr<MemoryLink> link;
    std::unique_ptr<Replicator> rep;
    std::vector<std::string> said;
    std::vector<double> event_times;
    double loading = 0;  // seconds; negative: never ready
    double busy = 0;     // seconds between receive() and flush()
    bool still = false;  // does not run at the moment
    std::function<bool(PeerId, std::span<Entity* const>, Bytes)> approves;
    std::function<float(const Entity&, PeerId)> urgency;
    std::function<void(const std::string&)> on_said;  // to do something from inside a callback
    std::function<void()> plays;                      // what it does in every frame

    Replicator* operator->() const { return rep.get(); }

    void frame() {
        if (still) return;
        const double now = net_.now + link->clock_offset;
        rep->receive(now);
        if (ready_at_ <= net_.now) {
            ready_at_ = 1e9;
            rep->world_ready(rep->world());
        }
        if (plays) plays();
        rep->flush(now + busy);
    }
    /// What was said since the last time.
    std::vector<std::string> heard() { return std::exchange(said, {}); }

    void world_opened() override {
        if (loading >= 0) ready_at_ = net_.now + loading;
        say("world " + std::to_string(rep->world()));
    }
    void resynced() override { say("resynced"); }
    void ended() override { say("ended"); }
    void spawned(Entity& e) override { say("spawned " + name(e)); }
    void despawned(Entity& e) override { say("despawned " + name(e)); }
    void owner_changed(Entity& e, PeerId before, Bytes args) override {
        say("owner " + name(e) + ": " + std::to_string(before) + " -> " + std::to_string(e.owner) + note(args));
    }
    void state_changed(Entity& e, FieldId f) override { say("state " + name(e) + "." + std::to_string(f) + " = " + text(e.state(f))); }
    void streamed(Entity& e, FieldId f) override { say("stream " + name(e) + "." + std::to_string(f) + " = " + text(e.stream(f))); }
    void refused(std::span<Entity* const> group, Bytes args) override {
        std::string s = "refused";
        for (Entity* e : group) s += " " + name(*e);
        say(s + note(args));
    }
    void event(Entity* about, EventKind kind, Bytes b, PeerId from, double time) override {
        event_times.push_back(time);
        say("event " + std::to_string(kind) + (about ? " about " + name(*about) : "") + " from " + std::to_string(from) + note(b));
    }
    void peer_joined(PeerId p) override { say("joined " + std::to_string(p)); }
    void peer_left(PeerId p) override { say("left " + std::to_string(p)); }
    void peer_silent(PeerId p, bool silent) override { say((silent ? "silent " : "back ") + std::to_string(p)); }
    bool approve(PeerId who, std::span<Entity* const> group, Bytes args) override { return !approves || approves(who, group, args); }
    float priority(const Entity& e, PeerId to) override { return urgency ? urgency(e, to) : 1; }

private:
    static std::string name(const Entity& e) { return std::to_string(creator_of(e.id)) + ":" + std::to_string(counter_of(e.id)); }
    static std::string note(Bytes args) { return args.empty() ? "" : " (" + text(args) + ")"; }
    void say(std::string s) {
        said.push_back(s);
        if (on_said) on_said(s);
    }

    MemoryNet& net_;
    double ready_at_ = 1e9;
};

/// Everything that can be read on a machine. Times go over the wire in steps of a tenth of a millisecond, and the host has them as they were: two pictures are the same when no time in them is a
/// millisecond beside. (As text the last digit was another one in one of 60,000 games.)
struct Picture {
    struct Line {
        std::string said;
        std::vector<double> times;
        auto operator<=>(const Line&) const = default;
    };
    std::vector<Line> lines;

    std::string text() const {
        std::string all;
        for (const Line& l : lines) {
            all += l.said;
            for (double t : l.times) all += testing::format(" %.4f", t);
            all += "\n";
        }
        return all;
    }
    friend bool operator==(const Picture& a, const Picture& b) {
        return std::ranges::equal(a.lines, b.lines, [](const Line& x, const Line& y) {
            return x.said == y.said && std::ranges::equal(x.times, y.times, [](double s, double t) { return std::abs(s - t) < 1e-3; });
        });
    }
};

/// The host with an open world and others who have entered it.
struct Table {
    MemoryNet net;
    std::array<std::unique_ptr<Machine>, kMaxPeers> machines;

    explicit Table(int players, u64 seed = 1) : net(seed) {
        complaints.clear();
        net.now = 100;
        machines[0] = std::make_unique<Machine>(net, kHost);
        tick();
        (*this)[0]->open_world(bytes("one"));
        for (int p = 1; p < players; p++) join(PeerId(p));
        run(0.3);
        for (auto& m : machines)
            if (m) {
                CHECK((*m)->in_world());
                m->said.clear();
            }
    }
    Machine& operator[](int p) { return *machines[size_t(p)]; }
    Machine& join(PeerId p) {
        machines[p] = nullptr;
        machines[p] = std::make_unique<Machine>(net, p);
        return *machines[p];
    }
    void tick() {
        net.now += 1.0 / 72;
        for (auto& m : machines)
            if (m) m->frame();
    }
    void run(double seconds) {
        for (const double end = net.now + seconds; net.now < end;) tick();
    }

    /// All registries in the world say the same.
    void check_equal() {
        for (int p = 1; p < kMaxPeers; p++)
            if (machines[size_t(p)]) CHECK_MSG(picture(p) == picture(0), "machine %d:\n%smachine 0:\n%s", p, picture(p).text().c_str(), picture(0).text().c_str());
    }
    /// Everything that can be read on machine p.
    Picture picture(int p) {
        Replicator& rep = *(*this)[p].rep;
        Picture all;
        for (const KindRules& k : kRules) {
            std::vector<Picture::Line> lines;
            rep.each(k.kind, [&](Entity& e) {
                std::vector<std::pair<std::string, double>> fields;
                e.each_state([&](FieldId f, Bytes v) { fields.push_back({" " + std::to_string(f) + "=" + text(v), 0}); });
                e.each_stream([&](FieldId f, Bytes v, double t) { fields.push_back({testing::format(" ~%d=%s@", f, text(v).c_str()), t}); });
                std::ranges::sort(fields);
                Picture::Line line;
                line.said = testing::format("%s %d:%u of %d since %u [%s]%s%s", k.name, creator_of(e.id), counter_of(e.id), e.owner, e.epoch,
                                                   text(e.info()).c_str(), e.confirmed ? "" : " unconfirmed", e.claiming ? " claiming" : "");
                for (const auto& [f, t] : fields) line.said += f, line.times.push_back(t);
                lines.push_back(line);
            });
            std::ranges::sort(lines);
            all.lines.insert(all.lines.end(), lines.begin(), lines.end());
        }
        return all;
    }
};

/// Takes the next frame of `from` to the host that has this text in it out of the network. It arrives when the
/// test says so.
class LateFrame {
public:
    LateFrame(Table& t, PeerId from, std::string_view what) : t_(t), from_(from) {
        t.net.tap = [this, what = std::string(what)](PeerId sender, PeerId, Channel channel, std::vector<u8>& message) {
            if (sender != from_ || channel != Channel::Unreliable || !frame_.empty() || text(message).find(what) == std::string::npos) return true;
            frame_ = message;
            return false;
        };
    }
    ~LateFrame() { t_.net.tap = nullptr; }
    LateFrame(const LateFrame&) = delete;
    LateFrame& operator=(const LateFrame&) = delete;

    void arrives() {
        CHECK(!frame_.empty());
        t_[from_].link->send(kHost, Channel::Unreliable, frame_);
    }

private:
    Table& t_;
    const PeerId from_;
    std::vector<u8> frame_;
};

inline void check_said(Machine& m, std::vector<std::string> expected, const char* file, int line, bool any_order = false) {
    auto heard = m.heard();
    if (any_order) {
        std::ranges::sort(heard);
        std::ranges::sort(expected);
    }
    if (heard == expected) return;
    std::string all = "it said:";
    for (const auto& s : heard) all += "\n    " + s;
    all += "\n  and not:";
    for (const auto& s : expected) all += "\n    " + s;
    testing::report_failure(file, line, "what the machine said", all);
}
#define CHECK_SAID(machine, ...) check_said(machine, std::vector<std::string>{__VA_ARGS__}, __FILE__, __LINE__)
#define CHECK_SAID_IN_ANY_ORDER(machine, ...) check_said(machine, std::vector<std::string>{__VA_ARGS__}, __FILE__, __LINE__, true)

// ---- what the tests say often
inline constexpr FieldId kA = 1, kB = 2;

inline bool claim(Machine& m, EntityId id, std::string_view args = "") { return m->claim({&id, 1}, bytes(args)); }
inline bool give(Machine& m, EntityId id, PeerId to, std::string_view args = "") { return m->give({&id, 1}, to, bytes(args)); }
inline bool stream(Machine& m, EntityId id, std::string_view value) { return m->set_stream(id, kA, bytes(value), m->host_time()); }
inline int owner(Machine& m, EntityId id) { return m->find(id) ? m->find(id)->owner : -1; }
inline std::string state(Machine& m, EntityId id, FieldId f = kA) { return m->find(id) ? text(m->find(id)->state(f)) : "?"; }
inline std::string pose(Machine& m, EntityId id) { return m->find(id) ? text(m->find(id)->stream(kA)) : "?"; }

/// A thing of peer `p` that everybody knows.
inline EntityId thing(Table& t, int p, std::string_view value = "new") {
    const FieldValue s{kA, bytes(value)}, pose{kA, bytes("p0")};
    const EntityId id = t[p]->spawn(kThing, {}, {&s, 1}, {&pose, 1});
    t.run(0.2);
    for (auto& m : t.machines)
        if (m) m->said.clear();
    return id;
}
/// Everything has been answered, all say the same, and nobody has complained.
inline void check_quiet(Table& t) {
    t.run(0.5);
    t.check_equal();
    for (auto& m : t.machines) {
        if (!m) continue;
        CHECK_EQ((*m)->stats().requests_waiting, size_t(0));
        CHECK_EQ((*m)->stats().resyncs, u64(0));
        CHECK_EQ(m->link->drops, 0);
    }
    for (const std::string& c : complaints) CHECK_MSG(false, "%s", c.c_str());
}

}  // namespace coop::rep
