// What a frame costs when four players walk about and nobody comes, dies or goes: memory of the system, time, bytes.
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <new>

#include "evening.hpp"

// The address sanitizer has its own.
#if !defined(__SANITIZE_ADDRESS__)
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
namespace {
long long g_allocations = 0;
}
#endif

namespace coop::bodies {

TEST(Cost_AFrameOfFourPlayers) {
    using Clock = std::chrono::steady_clock;
    Evening e{21, 4, {0.04, 0.02, 0.02}};
    e.run(1.5);
    e.each([&](Seat& s) {
        s.arrive({float(s.id) * 2, 0, 0});
        s.going = {0.5f, 0, 0.3f};
        s.busy_fingers = true;
        s.core.me.show_own_body(true);
        // Everybody has been shot at.
        for (int i = 0; i < 20; i++) s.core.me.hurt({Hurt::By::Bullet, 8, s.player.eyes.p + any_point(e.random, 0.4f), {0, 0, 1}}, e.net.now);
        s.player.health = 60;
    });
    e.run(5);

    long long allocated = 0, before = 0, frames = 0;
    double seconds = 0;
    Clock::time_point begun;
    for (auto& s : e.seats)
        s->watch = [&](bool begins) {
            if (begins) {
                before = g_allocations;
                begun = Clock::now();
            } else {
                seconds += std::chrono::duration<double>(Clock::now() - begun).count();
                allocated += g_allocations - before;
                frames++;
            }
        };
    u64 bytes = 0;
    e.net.tap = [&](rep::PeerId from, rep::PeerId, rep::Channel, std::vector<u8>& message) {
        if (from == 1) bytes += message.size();
        return true;
    };
    constexpr double kSeconds = 10;
    e.run(kSeconds);
    const double micros = seconds * 1e6 / double(frames / 2);
    CHECK_MSG(allocated == 0, "%lld allocations in %lld frames", allocated, frames / 2);
#if !defined(__SANITIZE_ADDRESS__)
    CHECK(g_allocations > 1000);  // it does count: the network of the test takes memory all the time
#endif
    CHECK_MSG(double(bytes) / kSeconds < 6000, "%.0f bytes per second from one player", double(bytes) / kSeconds);
#ifndef _DEBUG
    CHECK_MSG(micros < 200, "%.1f microseconds for a frame", micros);
#endif
    if (testing::option("cost")) std::printf("        %.1f microseconds a frame, %.0f bytes a second\n", micros, double(bytes) / kSeconds);
    e.each([](Seat& s) { s.watch = nullptr; });
}

}  // namespace coop::bodies
