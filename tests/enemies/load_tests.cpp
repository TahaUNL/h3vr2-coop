// What it costs: bytes for each client, work memory, time. 64 sosigs and 32 drones are more than the largest
// level is believed to have.
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <new>

#include "model.hpp"

#if !defined(__SANITIZE_ADDRESS__)
#define COUNT_ALLOCATIONS 1
namespace {
std::atomic<long long> g_allocations{0};
}
void* operator new(std::size_t size) {
    void* p = std::malloc(size ? size : 1);
    if (!p) throw std::bad_alloc();
    g_allocations++;
    return p;
}
void operator delete(void* p) noexcept { std::free(p); }
void* operator new[](std::size_t size) { return operator new(size); }
void operator delete[](void* p) noexcept { operator delete(p); }
void operator delete(void* p, std::size_t) noexcept { operator delete(p); }
void operator delete[](void* p, std::size_t) noexcept { operator delete(p); }
#else
#define COUNT_ALLOCATIONS 0
namespace {
long long g_allocations = 0;
}
#endif

using namespace enemies_test;

namespace {

/// Everybody alive, nothing happens but what `each` does to them in every frame.
struct Crowd {
    Model model;
    explicit Crowd(int clients, int sosigs, int bots, u32 seed = 5) : model(plan(clients, sosigs, bots, seed)) {
        model.host_link->budget_per_flush = 20000;
        for (auto& s : model.scene.sosigs) s->nobody = false;
        model.run(4, false);
        for (auto& m : model.machines) REQUIRE(m->registry->in_world());
    }
    static Plan plan(int clients, int sosigs, int bots, u32 seed) {
        Plan p;
        p.seed = seed;
        p.clients = clients, p.sosigs = sosigs, p.bots = bots;
        p.quality = {0.02, 0.01, 0.01, 0};
        p.come_and_go = p.worlds = false;
        return p;
    }
    /// Bytes per second that a client gets while `each` runs.
    template <class F>
    double bytes_per_second(double seconds, F&& each) {
        size_t before = 0, after = 0;
        for (auto& m : model.machines) before += m->link->bytes_in;
        for (int i = 0; i < int(seconds * kSecond); i++) {
            each();
            model.frame();
        }
        for (auto& m : model.machines) after += m->link->bytes_in;
        return double(after - before) / seconds / double(model.machines.size());
    }
};

/// He walks at 1.5 m/s around the place where he was put.
void walk(Sosig& s, float t) {
    const Vec3 way{std::cos(t * 0.5f + float(s.serial)) * 1.5f * kDt, 0, std::sin(t * 0.5f + float(s.serial)) * 1.5f * kDt};
    for (Pose& link : s.links) link.p += way, link.q = normalized(axis_angle({0, 1, 0}, 0.3f * kDt) * link.q);
}
void place(Sosig& s, Vec3 at) {
    const Vec3 way = at - s.links[puppet::kTorso].p;
    for (Pose& link : s.links) link.p += Vec3{way.x, 0, way.z};
}

/// Bytes of the values themselves that the newest second of a stream needs: how often one enemy is sent.
double samples_per_second(float distance_to_player, bool fights) {
    Crowd crowd(1, 1, 0);
    Sosig& s = *crowd.model.scene.sosigs[0];
    Machine& m = *crowd.model.machines[0];
    place(s, m.eyes.p + Vec3{distance_to_player, 0, 0});
    s.mood = fights ? Mood::InCombat : Mood::None;
    crowd.model.scene.frozen = true;
    crowd.bytes_per_second(1, [] {});
    const rep::Entity* e = m.registry->find(s.entity);
    REQUIRE(e);
    double last = 0;
    int samples = 0;
    float t = 0;
    crowd.bytes_per_second(10, [&] {
        t += kDt;
        for (Pose& link : s.links) link.p.y += 0.05f * std::cos(t * 4) * kDt * 4, link.p.x += (i32(t) % 2 ? 0.5f : -0.5f) * kDt;
        if (e->stream_time(enemy_stream::kLinks) != last) last = e->stream_time(enemy_stream::kLinks), samples++;
    });
    return samples / 10.0;
}

}  // namespace

TEST(Load_RateFollowsTheDistance) {
    const double near = samples_per_second(8, false), middle = samples_per_second(28, false), far = samples_per_second(90, false);
    const double fight = samples_per_second(28, true);
    std::printf("  samples per second: near %.1f, middle %.1f, far %.1f, in a fight %.1f\n", near, middle, far, fight);
    CHECK_IN_RANGE(near, 16, 19);
    CHECK_IN_RANGE(middle, 8, 10);
    CHECK_IN_RANGE(far, 2, 3.6);
    CHECK_IN_RANGE(fight, 16, 19);
}

TEST(Load_WhoLiesOrStandsStillCostsNothing) {
    // The network says something also when there is nothing to say.
    const double anyway = Crowd(3, 0, 0).bytes_per_second(20, [] {});
    Crowd crowd(3, 40, 10);
    Scene& scene = crowd.model.scene;
    for (size_t i = 0; i < scene.sosigs.size(); i += 2) scene.die(*scene.sosigs[i], kNoPeer);
    for (auto& s : scene.sosigs) s->despawn_at = 1e9, s->bleed_rate = 0;
    crowd.model.run(3, false);
    scene.frozen = true;
    crowd.model.run(3, false);
    const double nothing = crowd.bytes_per_second(20, [] {}) - anyway;
    // A body at rest still trembles a little.
    Random jitter(1);
    std::vector<puppet::Links> at;
    for (auto& s : scene.sosigs) at.push_back(s->links);
    const double all = crowd.bytes_per_second(20, [&] {
        for (size_t i = 0; i < at.size(); i++)
            for (int k = 0; k < kLinks; k++) scene.sosigs[i]->links[size_t(k)].p = at[i][size_t(k)].p + Vec3{0, jitter.f(-0.0005f, 0.0005f), 0};
    }) - anyway;
    std::printf("  40 enemies and 10 drones at rest: %.0f bytes per second for a client more than without them, trembling %.0f\n", nothing, all);
    CHECK_MSG(nothing < 100 && all < 150, "%g and %g bytes per second", nothing, all);
}

TEST(Load_SixtyFourEnemiesAndThirtyTwoDrones) {
    Crowd crowd(3, 64, 32);
    Model& model = crowd.model;
    Scene& scene = model.scene;
    // The worst that can be: everybody walks and fights right beside everybody.
    Random r(2);
    for (auto& m : model.machines) m->eyes.p = {r.f(-3, 3), 1.6f, r.f(-3, 3)};
    for (auto& s : scene.sosigs) place(*s, {r.f(-8, 8), 0, r.f(-8, 8)}), s->mood = Mood::InCombat, s->bleed_rate = 0, s->mustard = 1e9f;
    scene.frozen = true;
    float t = 0;
    const auto move = [&] {
        t += kDt;
        for (auto& s : scene.sosigs) walk(*s, t);
        for (auto& b : scene.bots) b->pose.p.x += 2 * kDt * std::cos(t + float(b->serial));
    };
    const double worst = crowd.bytes_per_second(20, move);

    // As a level usually is: ten near, the others in other rooms.
    int n = 0;
    for (auto& s : scene.sosigs) {
        const bool near = n++ < 10;
        place(*s, near ? Vec3{r.f(-10, 10), 0, r.f(-10, 10)} : Vec3{r.f(60, 120), 0, r.f(-60, 60)});
        s->mood = near ? Mood::InCombat : Mood::None;
    }
    for (auto& b : scene.bots) b->pose.p = {r.f(60, 120), 2, r.f(-60, 60)};
    crowd.bytes_per_second(2, move);
    const double usual = crowd.bytes_per_second(20, move);
    std::printf("  bytes per second for a client: %.1f KB with all of them beside him, %.1f KB usually\n", worst / 1000, usual / 1000);
    CHECK(worst < 40000);
    CHECK(usual < 20000);
    for (auto& s : scene.sosigs) s->mustard = 100;
    model.settle_and_compare();
}

TEST(Load_TimeAndMemory) {
    Crowd crowd(1, 64, 32);
    Model& model = crowd.model;
    Scene& scene = model.scene;
    for (auto& s : scene.sosigs) s->mustard = 1e9f, s->bleed_rate = 0;
    scene.frozen = true;
    float t = 0;
    using Clock = std::chrono::steady_clock;
    double host_time = 0, client_time = 0;
    long long host_memory = 0, client_memory = 0;
    int frames = 0;
    Machine& m = *model.machines[0];
    for (int i = 0; i < 72 * 20; i++) {
        t += kDt;
        for (auto& s : scene.sosigs) walk(*s, t);
        model.now += double(kDt);
        model.air.clock = scene.now = model.now;
        model.host_registry->receive(model.now);
        const bool count = i > 72 * 10;
        long long before = g_allocations;
        auto from = Clock::now();
        model.host->late(model.now);
        host_time += count ? std::chrono::duration<double, std::micro>(Clock::now() - from).count() : 0;
        host_memory += count ? g_allocations - before : 0;
        model.host_registry->flush(model.now);
        m.registry->receive(model.now);
        before = g_allocations;
        from = Clock::now();
        m.client->update(model.now);
        client_time += count ? std::chrono::duration<double, std::micro>(Clock::now() - from).count() : 0;
        client_memory += count ? g_allocations - before : 0;
        m.registry->flush(model.now);
        frames += count;
    }
    std::printf("  64 walking enemies and 32 drones: host %.0f us, client %.0f us per frame on this machine; %lld and %lld allocations in %d frames\n",
                host_time / frames, client_time / frames, host_memory, client_memory, frames);
#if COUNT_ALLOCATIONS
    CHECK_EQ(client_memory, 0);
    CHECK_EQ(host_memory, 0);
#endif
}
