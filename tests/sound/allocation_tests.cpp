// Once it is warm, telling and playing takes no memory from the system.
#include <atomic>
#include <cstdlib>
#include <new>

#include "game/schema.hpp"
#include "game/sound/core.hpp"
#include "made_up_table.hpp"
#include "testing.hpp"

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

using namespace coop;
using namespace coop::sound;

namespace {

/// A game that remembers nothing but how long its sounds last.
class Plain final : public Port {
public:
    double time = 10;
    std::array<double, 4096> begun{};
    Voice last = 0;

    rep::PeerId self() const override { return 0; }
    double host_time() const override { return time; }
    double playback(rep::PeerId) const override { return time - 0.1; }
    bool in_world(rep::PeerId) const override { return true; }
    rep::PeerId owner(rep::EntityId e) const override { return rep::PeerId(e == 100 ? 2 : 0); }
    bool is_player(rep::EntityId e) const override { return e == 100; }
    bool send(rep::EventKind, Bytes, rep::Audience, rep::Delivery) override { return true; }
    Source what_is(Object o) override {
        Source s;
        s.is = Source::Is::Item;
        s.entity = rep::EntityId(o);
        s.mine = true;
        return s;
    }
    Nearby around(Vec3, float) override { return {}; }
    bool ears(rep::PeerId, Vec3& out) override { return out = {}, true; }
    bool where(rep::EntityId, int, Pose& out) override { return out = {{1, 0, 0}, {}}, true; }
    bool known(const Event&) override { return true; }
    Voice play(const Sound&, int, const Pose&) override {
        begun[++last % begun.size()] = time;
        return last;
    }
    bool cry(bool, Sound&) override { return false; }
    void put(int, const Pose&) override {}
    Life life(Voice v) override { return time - begun[v % begun.size()] < 0.4 ? Life::Sounds : Life::Over; }
    void turn(Voice, Dial, float) override {}
    void stop(Voice) override {}
    void forget(Voice) override {}
    void running(const Table&, std::vector<std::pair<Made, Voice>>&) override {}
    void raise_music() override {}
    Person person(rep::EntityId) override { return Person::Nobody; }
    bool of_a_shut_store(const Sound&) override { return false; }
    void hush(rep::EntityId) override {}
};

}  // namespace

#if !defined(_DEBUG)  // there every container has an allocation of its own to watch over it
TEST(Allocation_NoneOnceItIsWarm) {
    Plain port;
    Core core(made_up_table(), port);
    core.session_started();
    std::vector<Sound> theirs(4);
    for (size_t i = 0; i < theirs.size(); i++) {
        theirs[i].event = made_up(kTrigger + int(i));
        theirs[i].from = 100;
        theirs[i].at = {1, 0, 0};
    }
    std::vector<u8> sounds, news;
    encode(made_up_table(), theirs, sounds);
    News n{1, News::What::Goes, theirs[0]};
    n.sound.event = made_up(kHorn);
    const auto run = [&](int frames) {
        for (int i = 0; i < frames; i++) {
            port.time += 1.0 / 72;
            for (rep::PeerId p = 1; p < 4; p++) core.event(game::kSound, sounds, p, port.time);
            if (i % 20 == 0) {
                n.number++;
                news.clear();
                encode(made_up_table(), std::span<const News>(&n, 1), news);
                core.event(game::kLongSound, news, 2, port.time);
            }
            core.update(port.time);
            Made made;
            made.object = 7;
            for (int e : {kTrigger, kHammer, kBack}) {
                made.sound.event = made_up(e);
                core.asks(made);
            }
            if (core.clashes(8, 0, {2, 0, 0})) {
                made.sound.event = made_up(kClack);
                made.sound.at = {2, 0, 0};
                made.sound.clash = true;
                made.object = 0;
                core.asks(made);
            }
            core.late(port.time, i % 2 == 0);
        }
    };
    run(72 * 30);
    const u32 heard = core.counts().heard, told = core.counts().told;
    const long long before = g_allocations;
    run(72 * 30);
    CHECK_MSG(g_allocations == before, "%lld allocations", g_allocations - before);
    CHECK(core.counts().heard > heard + 5000);
    CHECK(core.counts().told > told + 1000);
    CHECK(core.counts().followed > 100);
}
#endif
