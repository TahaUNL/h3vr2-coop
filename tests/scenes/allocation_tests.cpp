// The core takes no memory while nothing changes: in the hub, in a level, with somebody dead, with a countdown.
#include <atomic>
#include <cstdlib>
#include <new>

#include "party.hpp"

namespace {
std::atomic<bool> g_counting{false};
std::atomic<long long> g_allocations{0};
}  // namespace

void* operator new(std::size_t size) {
    void* p = std::malloc(size ? size : 1);
    if (!p) throw std::bad_alloc();
    if (g_counting) g_allocations++;
    return p;
}
void operator delete(void* p) noexcept { std::free(p); }
void* operator new[](std::size_t size) { return operator new(size); }
void operator delete[](void* p) noexcept { operator delete(p); }
void operator delete(void* p, std::size_t) noexcept { operator delete(p); }
void operator delete[](void* p, std::size_t) noexcept { operator delete(p); }

using namespace made_up;

namespace {

/// Of all cores together in so many seconds.
long long allocations(Party& p, double seconds) {
    g_allocations = 0;
    g_core_runs = [](bool runs) { g_counting = runs; };
    p.run(seconds);
    g_core_runs = nullptr;
    return g_allocations;
}

}  // namespace

TEST(Allocations_NoneWhileNothingChanges) {
    Party p(4, 91);
    CHECK_EQ(allocations(p, 3), 0);  // without a session
    p.open_session();
    p.join(1);
    p.join(2);
    CHECK(allocations(p, 3) > 0);  // they are on their way: this can be counted
    REQUIRE(p.until(20, [&] { return p.all_ready(); }));
    p.run(1);
    CHECK_EQ(allocations(p, 3), 0);

    p.host().game.start_run(new_run(p.random, true));
    p.run(2);
    REQUIRE(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }));
    p[1].game.crush_capsule(0.5f, 20);
    p.run(1);
    CHECK_EQ(allocations(p, 3), 0);
    p[1].game.walk_to_exit();
    p.run(0.3);
    p[1].game.pull_exit({.to_hub = false, .stage = {0, 1}});
    p[2].game.die();
    p.run(1);
    CHECK(p[2].core.run_view().countdown.running && p[2].core.death().dead);
    CHECK_EQ(allocations(p, 3), 0);

    // Somebody waits at home for the next level.
    REQUIRE(p.until(60, [&] { return p.host().game.kind() == Kind::Scoreboard && p.all_together(); }));
    p.join(3);
    REQUIRE(p.until(10, [&] { return p[3].core.step() == scene::Journey::Step::Wait; }));
    p.run(1);
    CHECK_EQ(allocations(p, 3), 0);
}
