// What an ordinary frame costs: no memory of the system, and few questions to the game, which are the expensive part there.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <new>

#include "game/schema.hpp"
#include "party.hpp"
#include "testing.hpp"

namespace {
bool g_in_core = false;
long long g_allocations = 0;
}  // namespace

// The address sanitizer has its own.
#if !defined(__SANITIZE_ADDRESS__)
void* operator new(std::size_t size) {
    void* p = std::malloc(size ? size : 1);
    if (!p) throw std::bad_alloc();
    g_allocations += g_in_core;
    return p;
}
void operator delete(void* p) noexcept { std::free(p); }
void* operator new[](std::size_t size) { return operator new(size); }
void operator delete[](void* p) noexcept { operator delete(p); }
void operator delete(void* p, std::size_t) noexcept { operator delete(p); }
void operator delete[](void* p, std::size_t) noexcept { operator delete(p); }
#endif

namespace coop::items {

namespace {

using Clock = std::chrono::steady_clock;

struct Bill {
    std::map<std::string, long long> calls;
    double seconds = 0;  // in the core, without the game
    Clock::time_point since;
    void start() { since = Clock::now(), g_in_core = true; }
    void stop() { g_in_core = false, seconds += std::chrono::duration<double>(Clock::now() - since).count(); }
};

/// Between the core and the game: what happens behind it does not count.
class Meter final : public Port {
public:
    Meter(World& world, Bill& bill) : w(world), bill(bill) {}

#define THROUGH(type, name, parameters, ...)       \
    type name parameters override {                \
        const Pause pause(*this, #name);           \
        return w.name(__VA_ARGS__);                \
    }
    THROUGH(void, births, (std::vector<Born>& o), o)
    THROUGH(void, held, (Hand h, std::vector<Thing>& o), h, o)
    THROUGH(EntityId, handle_in, (Hand h), h)
    THROUGH(bool, grasping, (Hand h), h)
    THROUGH(void, in_slots, (std::vector<Thing>& o), o)
    THROUGH(Spot, where, (Thing t), t)
    THROUGH(void, group, (Thing t, std::vector<Thing>& o), t, o)
    THROUGH(void, stored_in, (Thing t, std::vector<Thing>& o), t, o)
    THROUGH(bool, irreplaceable, (Thing t), t)
    bool more_here() override { return w.more_here(); }  // two comparisons
    THROUGH(bool, only_here, (Thing t), t)
    THROUGH(bool, strange, (Thing t), t)
    THROUGH(u16, tell_as_another, (Thing t, bool on), t, on)
    THROUGH(bool, card, (Thing t), t)
    THROUGH(Pose, pose, (Thing t), t)
    THROUGH(bool, jumped, (Thing t), t)
    THROUGH(bool, asleep, (Thing t), t)
    THROUGH(bool, put_on_him, (Thing t), t)
    THROUGH(bool, stuck_in, (Thing t, Cut& c), t, c)
    THROUGH(bool, moved_here, (EntityId b), b)
    THROUGH(void, lead, (Thing t), t)
    THROUGH(void, unseen, (Thing t, bool on), t, on)
    THROUGH(bool, can_strike, (Thing t), t)
    THROUGH(Strikes, strikes, (u16 d), d)
    THROUGH(bool, adopt, (Thing t, const Cut& c), t, c)
    THROUGH(void, hand_over, (Thing a, Thing b), a, b)
    THROUGH(void, draw_out, (Thing t), t)
    THROUGH(void, leave_in_him, (Thing t), t)
    THROUGH(void, comes_off_the_blades, (Thing t), t)
    THROUGH(u32, mark, (Thing t), t)
    THROUGH(bool, at_rest, (Thing t), t)
    THROUGH(void, save, (Thing t, const Content* b, Saved& o, bool a), t, b, o, a)
    THROUGH(Progress, build, (u32 j, const BuildOrder& b, std::vector<Thing>& o), j, b, o)
    THROUGH(void, cancel_build, (u32 j), j)
    THROUGH(void, destroy, (Thing t), t)
    THROUGH(void, make_live, (Thing t, Vec3 v), t, v)
    THROUGH(void, put_on_rails, (Thing t), t)
    THROUGH(bool, off_the_rails, (Thing t), t)
    THROUGH(void, park, (Thing t), t)
    THROUGH(void, move, (Thing t, const Pose& p), t, p)
    THROUGH(void, hide, (Thing t, bool h), t, h)
    THROUGH(void, in_a_body, (Thing t, bool i), t, i)
    THROUGH(void, out_of_reach, (Thing t, bool o), t, o)
    THROUGH(bool, hangs, (Thing t), t)
    THROUGH(bool, opened, (Thing t, Opened& o), t, o)
    THROUGH(bool, is_bag, (Thing t), t)
    THROUGH(Progress, follow, (u32 j, Thing t, const Changes& c), j, t, c)
    THROUGH(void, in_a_hand, (Thing t, bool o, bool r), t, o, r)
    THROUGH(void, show_open, (Thing t, const Opened& o, bool h, bool a), t, o, h, a)
    THROUGH(bool, folds, (Thing t), t)
    THROUGH(bool, lay_of, (Thing b, Thing t, Lay& o, std::vector<Thing>& a), b, t, o, a)
    THROUGH(bool, as_told, (const std::vector<Thing>& a, const Content& c), a, c)
    THROUGH(bool, lies_in, (const std::vector<Thing>& a, const Content& c), a, c)
    THROUGH(bool, take_out, (Thing b, const Lay& l, std::vector<Thing>& o), b, l, o)
    THROUGH(bool, laid, (Thing b, Thing t, Into& i, bool& s), b, t, i, s)
    THROUGH(bool, put_in, (Thing b, Thing t, const Into& i), b, t, i)
    THROUGH(void, put_back, (Thing b, const std::vector<Thing>& a), b, a)
    THROUGH(bool, near_a_hand, (Thing t), t)
    THROUGH(bool, separate, (Thing t), t)
    THROUGH(bool, in_a_player, (Thing t), t)
    THROUGH(void, let_players_pass, (Thing t, bool on), t, on)
    THROUGH(void, take_away, (Thing t), t)
    THROUGH(void, lock_pocket, (const Place& p, u16 d, Vec3 m), p, d, m)
    THROUGH(void, open_hand, (Hand h), h)
    THROUGH(bool, put_in_hand, (Hand h, Thing t), h, t)
    THROUGH(bool, stands_at, (Vec3& o), o)
    THROUGH(std::unique_ptr<Picture>, picture, (EntityId e, u16 d), e, d)
    THROUGH(std::unique_ptr<Look>, look, (EntityId e, u16 d), e, d)
    THROUGH(void, set_handle, (EntityId e, u16 d, const Pose& p, const Place* s, Vec3 m, Thing like), e, d, p, s, m, like)
    THROUGH(void, no_handle, (EntityId e), e)
    THROUGH(bool, is_person, (EntityId b), b)
    THROUGH(bool, a_stranger, (EntityId b), b)
    THROUGH(bool, pose_of, (EntityId b, int l, Pose& o), b, l, o)
    THROUGH(bool, slot_pose, (PeerId p, u8 s, Pose& o, Pose& b), p, s, o, b)
    THROUGH(bool, away, (PeerId p), p)
    THROUGH(InTube, in_tube, (PeerId p, u8 h, Vec3& m), p, h, m)
    THROUGH(const Measures*, measures, (u16 d), d)
    THROUGH(void, unholstered, (Thing t, Hand h), t, h)
    THROUGH(void, holstered, (Thing t), t)
    THROUGH(bool, eyes, (PeerId p, Vec3& o), p, o)
    THROUGH(bool, let_player_take, (Thing t, PeerId p), t, p)
    THROUGH(bool, sample_due, (EntityId e), e)
    THROUGH(double, sample_interval, (EntityId e), e)
    THROUGH(void, led_by_a_blade, (EntityId e), e)
    THROUGH(bool, sells, (u8 store), store)
    THROUGH(bool, on_a_shut_shelf, (u16 d, const Vec3& p), d, p)
    THROUGH(void, comes_to_me, (Thing t, bool by_itself), t, by_itself)
    THROUGH(bool, belongings_stay_with_their_owner, ())
    THROUGH(void, clear, (Clear c), c)
#undef THROUGH

private:
    struct Pause {
        Pause(Meter& m, const char* name) : bill(m.bill), was(g_in_core) {
            if (was) bill.stop(), bill.calls[name]++;
        }
        ~Pause() {
            if (was) bill.start();
        }
        Bill& bill;
        bool was;
    };
    World& w;
    Bill& bill;
};

}  // namespace

TEST(Cost_OfAnOrdinaryFrame) {
    // Three players, a lot lies around, each of them walks about with a gun in one hand and a magazine in the other, a gun in
    // the holster, and things in his stash.
    Bill bill;
    std::vector<std::unique_ptr<Meter>> meters;
    Rules rules;
    rules.players = 3;
    rules.loose = kSlowBuild ? 60 : 300;
    rules.enemies = 6;
    rules.way.latency = 0.03;
    rules.between = [&](World& w) -> Port& { return *meters.emplace_back(std::make_unique<Meter>(w, bill)); };
    rules.watch_core = [&](bool begins) { begins ? bill.start() : bill.stop(); };
    Party g(rules);
    REQUIRE(g.until(30, [&] { return g.everybody_in(); }));
    g.run(5);
    for (int m = 0; m < 3; m++) {
        World& w = *g.at(m).world;
        for (int h = 0; h < 2; h++) w.release(h);
        const Thing gun = g.make(m, kGun), magazine = g.make(m, kMagazine), other = g.make(m, kGun);
        g.run(0.5);
        REQUIRE(w.grab(0, other));
        g.run(0.3);
        REQUIRE(w.store(0, 2));
        REQUIRE(w.grab(0, gun) && w.grab(1, magazine));
        for (int i = 0; i < 40; i++) w.make(kJunk, {}, Origin::Play, 0, g.ledger.create("in the stash")).stash = true;
    }
    g.run(6);
    size_t items = 0;
    g.host().registry->each(game::kItem, [&](rep::Entity&) { items++; });
    bill = {};
    g_allocations = 0;
    const double seconds = kSlowBuild ? 1 : 10;
    g.run(seconds);
    CHECK(g.ok());
    const double frames = seconds / rules.frame * 3;
    long long calls = 0;
    std::vector<std::pair<long long, std::string>> most;
    for (auto& [name, n] : bill.calls) calls += n, most.push_back({n, name});
    std::sort(most.rbegin(), most.rend());
    std::printf("    %zu items: %.1f microseconds in the core per frame and player, %.0f questions to the game:", items, bill.seconds / frames * 1e6, double(calls) / frames);
    for (size_t i = 0; i < most.size() && i < 8; i++) std::printf(" %s %.1f", most[i].second.c_str(), double(most[i].first) / frames);
    std::printf("\n");
    CHECK_EQ(g_allocations, 0LL);
    CHECK_MSG(double(calls) / frames < 700, "%.0f questions per frame", double(calls) / frames);
}

}  // namespace coop::items
