// A level in which nothing happens costs no memory.
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <new>

#include "party.hpp"

namespace {
std::atomic<long long> g_allocations{0};

/// New memory is full of this, so that what was never set does not happen to be zero.
int rubbish() {
    static const int value = [] {
        const char* chosen = std::getenv("COOP_RUBBISH");
        return chosen ? std::atoi(chosen) & 0xFF : 0xA5;
    }();
    return value;
}
}  // namespace

void* operator new(std::size_t size) {
    g_allocations++;
    void* p = std::malloc(size ? size : 1);
    if (!p) throw std::bad_alloc();
    std::memset(p, rubbish(), size);
    return p;
}
void operator delete(void* p) noexcept { std::free(p); }
void* operator new[](std::size_t size) { return operator new(size); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

using namespace world_test;

TEST(World_NoMemoryIsTakenWhileNothingHappens) {
    Played l(1);
    l.at(1).level.things[size_t(l.host().level.all(Class::Lever)[0])].pull = 1;
    l.run(2);
    l.at(1).level.things[size_t(l.host().level.all(Class::Lever)[0])].pull = -1;
    const int machine = l.host().level.all(Class::VendingMachine)[0];
    l.each([&](Machine& m) { m.level.stand_before(machine); });
    l.run(0.5);
    l.at(1).level.press_app(machine, Screen::kShop);
    REQUIRE(l.calm());
    for (int i : {0, 1}) {
        Machine& m = l.at(i);
        double now = m.now();
        const long long before = g_allocations;
        for (int f = 0; f < 500; f++) {
            now += Party::kFrame;
            m.world.update({now, float(Party::kFrame)});
            m.world.late({now, float(Party::kFrame)});
        }
        CHECK_EQ(g_allocations - before, 0);
    }
}
