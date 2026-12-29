// A frame of the mod takes no memory from the system: 72 times a second that would be felt.
#include <atomic>
#include <cstdlib>
#include <memory>
#include <new>

#include "helpers.hpp"
#include "mod/game.hpp"
#include "mod/gauge.hpp"
#include "mod/mod.hpp"
#include "mod/reunion.hpp"
#include "mod/version.hpp"
#include "net/sim_network.hpp"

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
using namespace coop::mod;

namespace {

/// Opens a world and keeps a hundred things moving in it.
struct Busy final : Module {
    std::vector<rep::EntityId> things;
    u8 value = 0;
    Busy() : Module("busy", {3}) {}
    std::vector<rep::KindRules> rules() const override { return {{.kind = 3, .name = "thing"}}; }
    void session_started() override {
        app::registry().open_world(Bytes{&value, 1});
        app::registry().world_ready(app::registry().world());
        for (int i = 0; i < 100; i++) things.push_back(app::registry().spawn(3, Bytes{&value, 1}));
    }
    void late(const Frame&) override {
        if (!app::is_host() || !app::registry().network_tick()) return;
        value++;
        for (const rep::EntityId id : things) app::registry().set_stream(id, 1, Bytes{&value, 1}, app::registry().host_time());
    }
};
template <int N>
struct Quiet final : Module {
    Quiet() : Module("quiet", {3}, {1, 2}) {}
};

}  // namespace

TEST(Allocation_NoneInAFrame) {
    TestClock clock;
    TestFolder folder("allocation");
    write_all(folder / "inside/x", "");
    net::SimNetwork net(1);
    Outside o;
    o.open_socket = [&](u16 port) { return net.open_at({net::ipv4(10, 0, 0, 1), port ? port : u16(5000)}); };
    o.networks = [] { return std::vector<net::LocalNetwork>(); };
    o.make_game = make_game;
    o.player = [] { return u64(1); };
    Mod mod(std::move(o));
    REQUIRE(mod.begin({folder / "mod", folder / "inside", folder / "saves"}, {"build", "game"}));
    mod.modules().add<Busy>();
    mod.modules().add<Quiet<1>>();
    mod.modules().add<Quiet<2>>();
    mod.modules().add<Quiet<3>>();
    mod.install();

    struct Friend final : net::SessionListener {
    } friend_hears;
    net::SessionConfig c;
    c.me.compat = compat(0);
    std::unique_ptr<net::Session> other;
    auto run = [&](double seconds) {
        for (const double end = net.now + seconds; net.now < end;) {
            TestClock::now += 0.0139;
            net.now += 0.0139;
            mod.frame_start();
            mod.physics_step();
            mod.frame_end();
            if (!other) continue;
            other->receive(net.now);
            other->flush(net.now);
        }
    };
    session::host();
    run(0.1);
    REQUIRE(session::state() == session::State::Hosting);
    other = net::Session::join(net.open_at({net::ipv4(10, 0, 0, 2), 6000}), {net::ipv4(10, 0, 0, 1), net::kDefaultPort}, c, friend_hears);
    run(20.5);  // the numbers of the log come every ten seconds
    CHECK_EQ(session::players().size(), size_t(2));
    const long long before = g_allocations;
    run(8);
#if !defined(_DEBUG)  // there every container has an allocation of its own to watch over it
    CHECK_MSG(g_allocations == before, "%lld allocations in %d frames", g_allocations - before, int(8 / 0.0139));
#else
    CHECK(g_allocations > before);
#endif
}

/// Once a second, for whole evenings. Only the line itself, every ten seconds, may take what it needs.
TEST(Allocation_AskingTheHeadset) {
    using Asked = Headset::Asked;
    int asked = 0;
    Gauge gauge({.knows = [](Asked) { return true; },
                 .number = [&](Asked) { return asked++, std::optional<float>(0.5f); },
                 .count = [](Asked) { return std::optional<i32>(3); },
                 .cpu_clock = [] { return std::optional<float>(1920.0f); },
                 .gpu_clock = [] { return std::optional<float>(); }});
    const long long before = g_allocations;
    for (int i = 0; i < 720; i++) {
        gauge.frame(1 / 72.0, false);
        if (gauge.due(i / 72.0)) gauge.ask(i / 72.0);
    }
    CHECK_EQ(asked, 5 * 10);
#if !defined(_DEBUG)
    CHECK_EQ(g_allocations - before, 0LL);
#else
    (void)before;
#endif
    CHECK(gauge.line().starts_with("CPU 1920 MHz (most 1920), 50 % (most 50)"));
}

/// A guest who waits for his host plays meanwhile, for hours: what he reads once is put together once. Every two seconds a question goes out, and that may take what it needs.
TEST(Allocation_WaitingForTheHost) {
    struct Port final : ReunionPort {
        net::SimNetwork net{1};
        Note note;
        int told = 0;
        const Note* run_to_come_back_to() override { return &note; }
        void forget_that_run() override {}
        bool is_free() override { return true; }
        net::SearchConfig search_config() override { return {.compat = 5}; }
        std::unique_ptr<net::DatagramSocket> open_search_socket() override { return net.open_at({net::ipv4(10, 0, 0, 1), 40000}); }
        net::Identity identity() override {
            net::Identity me;
            me.compat = 5;
            return me;
        }
        bool come_along(const net::Endpoint&, u64) override { return false; }
        void tell(const std::string&) override { told++; }
    };
    struct Hears final : net::SessionListener {
    } hears;
    enum Host { Away, PlaysSomethingElse, HasAnotherVersion };
    for (const Host host : {Away, PlaysSomethingElse, HasAnotherVersion}) {
        Port port;
        port.note.run = 7;
        port.note.names = {"Hanna the Magnificent"};  // more than fits into a string without memory of its own
        port.note.addresses = {{net::ipv4(10, 0, 0, 2), net::kDefaultPort}};
        std::unique_ptr<net::Session> hers;
        if (host != Away) {
            net::SessionConfig c;
            c.me.name = "Hanna the Magnificent";
            c.me.compat = host == HasAnotherVersion ? 6 : 5;
            hers = net::Session::host(port.net.open_at(port.note.addresses[0]), c, hears);
        }
        Reunion reunion(port);
        double now = 0;
        int frames = 0, with = 0;
        const auto run = [&](double seconds) {
            for (const double end = now + seconds; now < end; frames++) {
                port.net.now = now += 0.0139;
                if (hers) hers->receive(now), hers->flush(now);
                const long long before = g_allocations;
                reunion.update(now, true);
                with += g_allocations != before;
            }
        };
        run(20);
        CHECK(port.told == 1 && reunion.step() == (host == Away ? Reunion::Step::Looking : host == PlaysSomethingElse ? Reunion::Step::Elsewhere : Reunion::Step::OtherVersion));
        frames = with = 0;
        run(20);
#if !defined(_DEBUG)
        CHECK_MSG(with <= 20, "%d: in %d of %d frames memory is asked for", int(host), with, frames);
#endif
        CHECK_EQ(port.told, 1);
    }
}
