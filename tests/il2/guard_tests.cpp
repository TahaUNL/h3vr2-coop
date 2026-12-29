// The boundary of a feature: errors stay inside, the breaker, what is running right now.
#include <stdexcept>

#include "base/log.hpp"
#include "fake_game.hpp"
#include "testing.hpp"

using coop::Feature;
using coop::guard;

namespace {
double g_now;
int g_errors, g_trips;
std::string g_last;

/// A quiet guard with a clock of its own for the length of a test.
struct Bench {
    Bench() {
        g_now = 1000;
        g_errors = g_trips = 0;
        coop::g_guard_clock = [] { return g_now; };
        coop::g_guard_callbacks = {[](Feature&, const char*, const char* text) {
                                       g_errors++;
                                       g_last = text;
                                   },
                                   [](Feature&) { g_trips++; }};
    }
    ~Bench() { coop::g_guard_callbacks = {}; }
};
}  // namespace

TEST(GuardKeepsErrorsInside) {
    Bench bench;
    Feature f{"doors"};
    int ran = 0;
    CHECK(guard(f, "open", [&] { ran++; }));
    CHECK(!guard(f, "open", [&] { il2::fail("door %d has no hinge", 7); }));
    CHECK(!guard(f, "close", [&] { throw std::runtime_error("std"); }));
    CHECK_EQ(g_last, std::string("close: C++ exception: std"));
    CHECK(!guard(f, "close", [&] { throw 5; }));
    CHECK(g_last.find("foreign exception") != std::string::npos);
    CHECK(ran == 1 && f.errors == 3 && g_errors == 3 && f.on());
}

TEST(BreakerTripsOnlyWhenErrorsComeFast) {
    Bench bench;
    auto bad = [] { il2::fail("bad"); };
    Feature slow{"slow"};
    for (int i = 0; i < 40; i++) {  // never five within ten seconds
        g_now += 2.6;
        guard(slow, "x", bad);
    }
    CHECK(slow.on() && g_trips == 0 && slow.errors == 40);

    Feature fast{"fast"};
    for (int i = 0; i < 4; i++) {
        g_now += 2.4;
        guard(fast, "x", bad);
    }
    CHECK(fast.on());
    g_now += 2.4;
    guard(fast, "x", bad);
    CHECK(fast.state == Feature::State::Tripped && g_trips == 1);

    int ran = 0;
    CHECK(!guard(fast, "x", [&] { ran++; }));
    CHECK_EQ(ran, 0);
    fast.set_on(true);
    CHECK(guard(fast, "x", [&] { ran++; }));
    for (int i = 0; i < 4; i++) guard(fast, "x", bad);  // the old errors no longer count
    CHECK(fast.on() && ran == 1);
    guard(fast, "x", bad);
    CHECK(!fast.on() && g_trips == 2);
}

TEST(BreakerObeysItsSettings) {
    Bench bench;
    Feature f{"strict"};
    f.trip_errors = 1;
    guard(f, "x", [] { il2::fail("once"); });
    CHECK(!f.on());
    Feature off{"off"};
    off.set_on(false);
    int ran = 0;
    CHECK(!guard(off, "x", [&] { ran++; }));
    CHECK(ran == 0 && off.errors == 0);
}

TEST(RunningNamesTheInnermostGuard) {
    Bench bench;
    Feature outer{"outer"}, inner{"inner"};
    CHECK(coop::g_running.feature == nullptr);
    guard(outer, "frame", [&] {
        CHECK_EQ(std::string(coop::g_running.feature), std::string("outer"));
        CHECK(coop::g_running.outer == nullptr);
        guard(inner, "door", [&] {
            CHECK_EQ(std::string(coop::g_running.what), std::string("door"));
            REQUIRE(coop::g_running.outer != nullptr);
            CHECK_EQ(std::string(coop::g_running.outer->what), std::string("frame"));
            il2::fail("leave the hard way");
        });
        CHECK_EQ(std::string(coop::g_running.what), std::string("frame"));
    });
    CHECK(coop::g_running.feature == nullptr && coop::g_running.what == nullptr);
}

TEST(LongErrorTextsAreCutNotOverrun) {
    Bench bench;
    Feature f{"long"};
    guard(f, "x", [] { throw il2::Error(il2::Error::Kind::Other, std::string(5000, 'a')); });
    CHECK_EQ(std::string(f.last_error).size(), sizeof f.last_error - 1);
    CHECK_EQ(g_last, "x: error: " + std::string(5000, 'a'));
}

TEST(TheFeatureKeepsOneLineAndTheLogGetsAll) {
    Bench bench;
    Feature f{"doors"};
    guard(f, "open", [] { throw il2::Error(il2::Error::Kind::Managed, "Door.Open(): System.Exception: stuck\n  at Door.Push ()\n  at Door.Open ()"); });
    CHECK_EQ(std::string(f.last_error), std::string("open: game exception: Door.Open(): System.Exception: stuck"));
    CHECK_EQ(g_last, f.last_error + std::string("\n  at Door.Push ()\n  at Door.Open ()"));

    static std::string logged;
    coop::g_guard_callbacks = {};
    coop::log::set_sink([](coop::log::Level, const char* line) { logged = line; });
    guard(f, "open", [] { throw il2::Error(il2::Error::Kind::Managed, "stuck\n" + std::string(3000, 'x')); });
    coop::log::set_sink(nullptr);
    CHECK_EQ(logged, "doors: open: game exception: stuck\n" + std::string(3000, 'x'));
}
