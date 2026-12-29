// The bolt: while it is shut nothing of the mod runs but for those who are awake always, whatever way leads to them.
#include <algorithm>
#include <stdexcept>
#include <string>

#include "fake_game.hpp"
#include "testing.hpp"

using namespace fake;
using coop::Bolt;
using coop::Feature;
using coop::g_bolt;
using coop::guard;
using coop::Stir;
using game::Sosig;
using il2::Hook;

namespace {

struct Bench {
    Bench() {
        start_game();
        g_bolt = {};
        coop::g_guard_callbacks = {[](Feature&, const char*, const char*) {}, [](Feature&) {}};
    }
    ~Bench() {
        for (il2::HookSwitch& s : switches) s.set_on(false);
        il2::remove_hooks();
        coop::g_guard_callbacks = {};
        g_bolt = {};
    }
    void keep(il2::HookSwitch s) { switches.push_back(s); }
    std::vector<il2::HookSwitch> switches;
};

using Heal = Hook<Sosig::M::Heal>;

}  // namespace

TEST(Bolt_HooksGuardsAndDelegates) {
    Bench b;
    Feature f{"doors"};
    int hooks = 0, events = 0, guards = 0;
    b.keep(Heal::before(f, [&](Sosig*, float& amount, bool&, il2::Flow<float>& flow) {
        hooks++;
        amount = 1000;
        flow.skip(-1);
    }));
    b.keep(Heal::after(f, [&](Sosig*, float&, bool&, float& result) {
        hooks++;
        result = -2;
    }));
    auto* action = il2::make_delegate<il2::Action<int>>(f, "count", [&](int) { events++; });
    Sosig* s = sosig();
    CHECK_EQ(s->Heal(5), -2.0f);
    g_bolt.shut = true;
    CHECK(!f.on() && f.state == Feature::State::On);  // it is not switched off
    s->_health() = 0;
    CHECK_EQ(s->Heal(5), 5.0f);  // as the game does it
    action->Invoke(1);
    CHECK(!guard(f, "open", [&] { guards++; }));
    CHECK(hooks == 2 && events == 0 && guards == 0 && g_bolt.passed == 0);
    g_bolt.shut = false;
    CHECK_EQ(s->Heal(5), -2.0f);
    action->Invoke(1);
    CHECK(hooks == 4 && events == 1 && f.errors == 0);
}

/// Some features are made of parts with a guard each and the same name.
TEST(Bolt_PartsWithTheirOwnGuard) {
    Bench b;
    Feature whole{"world"}, part{.name = "world", .trip_seconds = -1};
    g_bolt.shut = true;
    CHECK(!whole.on() && !part.on());
    // One that has given up has done so still when it wakes up.
    part.state = Feature::State::Tripped;
    g_bolt.shut = false;
    CHECK(whole.on() && !part.on());
}

TEST(Bolt_AwakeAlwaysPasses) {
    Bench b;
    Feature panel = coop::always_awake("panel"), again = coop::always_awake("panel"), doors{"doors"};
    int pressed = 0;
    b.keep(Heal::before(panel, [&](Sosig*, float&, bool&) { pressed++; }));
    b.keep(Heal::before(doors, [&](Sosig*, float&, bool&) { pressed += 100; }));
    g_bolt.shut = true;
    sosig()->Heal(1);
    CHECK(pressed == 1 && again.on() && g_bolt.passed == 0);
    panel.set_on(false);  // it can be switched off all the same
    sosig()->Heal(1);
    CHECK_EQ(pressed, 1);
    const auto& names = coop::names_of_the_awake();
    CHECK_EQ(std::count(names.begin(), names.end(), std::string("panel")), std::ptrdiff_t(1));
    CHECK_EQ(std::count(names.begin(), names.end(), std::string("doors")), std::ptrdiff_t(0));
    const std::vector<std::string> hooks = il2::hooks_of_the_awake();
    CHECK(hooks.size() == 1 && hooks[0].starts_with("before ") && hooks[0].find("Sosig.Heal(") != std::string::npos);
}

TEST(Bolt_StirIsOverWithTheCall) {
    Bench b;
    Feature f{"content"};
    g_bolt.shut = true;
    int asked = 0;
    {
        const Stir stir;
        CHECK(guard(f, "table", [&] {
            const Stir inside;
            asked++;
        }));
        CHECK(f.on());  // the inner one does not shut it
    }
    CHECK(!f.on() && asked == 1 && g_bolt.passed == 1);
    try {
        const Stir stir;
        throw std::runtime_error("out of the middle");
    } catch (const std::exception&) {
    }
    CHECK(!f.on());
    {
        const Stir stir;
        g_bolt.shut = false;  // woken by what it was asked
    }
    CHECK(f.on());
    // Who fails too often while it is asked is switched off as always.
    g_bolt.shut = true;
    for (int i = 0; i < 5; i++) {
        const Stir stir;
        guard(f, "table", [] { il2::fail("no"); });
    }
    CHECK(f.state == Feature::State::Tripped);
}

TEST(Bolt_UnsubscribesAsleep) {
    Bench b;
    Feature f{"doors"};
    Sosig* s = sosig();
    int calls = 0;
    il2::Subscription sub = il2::listen(f, "hurt", s, &Sosig::add_OnHurt, &Sosig::remove_OnHurt, [&](int) { calls++; });
    g_bolt.shut = true;
    static_cast<il2::Action<int>*>(seen().event)->Invoke(1);
    CHECK_EQ(calls, 0);
    sub.stop();
    CHECK(seen().event == nullptr && !f.on());
    f.set_on(false);
    il2::Subscription another = il2::listen(f, "hurt", s, &Sosig::add_OnHurt, &Sosig::remove_OnHurt, [&](int) { calls++; });
    another.stop();
    CHECK(seen().event == nullptr && f.state == Feature::State::Off);
}
