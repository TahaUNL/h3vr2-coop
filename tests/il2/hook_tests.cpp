// Hooks with several subscribers, and delegates that call C++.
#include "base/log.hpp"
#include "fake_game.hpp"
#include "testing.hpp"

using namespace fake;
using coop::Feature;
using game::Sosig;
using il2::Flow;
using il2::Hook;
using il2::Order;

namespace {

/// Quiet guard, and hooks that start from nothing in every test: each test uses a method of its own or
/// switches its callbacks off at the end.
struct Bench {
    Bench() {
        start_game();
        coop::g_guard_callbacks = {[](Feature&, const char* what, const char*) { last_what = what; }, [](Feature&) {}};
    }
    ~Bench() {
        for (il2::HookSwitch& s : switches) s.set_on(false);
        il2::remove_hooks();
        coop::g_guard_callbacks = {};
    }
    il2::HookSwitch& keep(il2::HookSwitch s) {
        switches.push_back(s);
        return switches.back();
    }
    std::vector<il2::HookSwitch> switches;
    static inline std::string last_what;
};

using Heal = Hook<Sosig::M::Heal>;
using TakeDamage = Hook<Sosig::M::TakeDamage>;

}  // namespace

TEST(HookSeesArgumentsAndResult) {
    Bench b;
    Feature f{"f"};
    Sosig* s = sosig();
    float amount_seen = 0, result_seen = 0;
    bool ran_seen = false;
    b.keep(Heal::before(f, [&](Sosig* self, float amount, bool) {
        CHECK(self == s);
        amount_seen = amount;
    }));
    b.keep(Heal::after(f, [&](Sosig*, float, bool, float& result, bool ran) {
        result_seen = result;
        ran_seen = ran;
        result += 1000;
    }));
    CHECK_EQ(s->Heal(5), 1005.0f);
    CHECK(amount_seen == 5 && result_seen == 5 && ran_seen);
    CHECK_EQ(s->_health(), 5.0f);
}

TEST(HookBeforeChangesArguments) {
    Bench b;
    Feature f{"f"};
    Sosig *s = sosig(), *other = sosig();
    b.keep(TakeDamage::before(f, [&](Sosig*, game::Damage& damage, int& hits) {
        damage.amount *= 2;
        damage.source = other;
        hits = 10;
    }));
    int hits = 1;
    s->_health() = 100;
    s->TakeDamage({7, nullptr, {}}, hits);
    CHECK_EQ(s->_health(), 86.0f);
    CHECK(seen().last_source == other);
    CHECK_EQ(hits, 11);
}

TEST(HookSkipReplacesTheOriginal) {
    Bench b;
    Feature f{"f"};
    Sosig* s = sosig();
    bool ran_seen = true, later_ran = false;
    b.keep(Heal::before(f, [](Sosig*, float, bool, Flow<float>& flow) { flow.skip(-1); }));
    b.keep(Heal::before(f, [&](Sosig*, float, bool, Flow<float>& flow) {
        later_ran = flow.skipped();
    }));
    b.keep(Heal::after(f, [&](Sosig*, float, bool, float&, bool ran) { ran_seen = ran; }));
    CHECK_EQ(s->Heal(5), -1.0f);
    CHECK(seen().heals == 0 && !ran_seen && later_ran);
}

TEST(HookCallbacksRunInOrder) {
    Bench b;
    Feature f{"f"};
    std::string order;
    auto say = [&](const char* text) { return [&order, text](Sosig*, float, bool) { order += text; }; };
    b.keep(Heal::before(f, say("c"), Order::Last));
    b.keep(Heal::before(f, say("b1")));
    b.keep(Heal::before(f, say("a"), Order::First));
    b.keep(Heal::before(f, say("b2")));
    b.keep(Heal::after(f, say("z"), Order::Last));
    b.keep(Heal::after(f, say("x"), Order::First));
    sosig()->Heal(1);
    CHECK_EQ(order, std::string("ab1b2cxz"));
}

TEST(HookFailureOfOneSubscriberLeavesNoTrace) {
    Bench b;
    Feature good{"good"}, bad{"bad"};
    Sosig *s = sosig(), *other = sosig();
    s->_health() = 100;
    int good_before = 0, good_after = 0;
    b.keep(TakeDamage::before(bad, [&](Sosig*& self, game::Damage& damage, int& hits, Flow<void>& flow) {
        self = other;
        damage.amount = 9999;
        hits = 50;
        flow.skip();
        il2::fail("changed my mind");
    }));
    b.keep(TakeDamage::before(good, [&](Sosig* self, game::Damage& damage, int& hits) {
        good_before++;
        CHECK(self == s && damage.amount == 7 && hits == 1);
    }));
    b.keep(TakeDamage::after(bad, [&](Sosig*& self, game::Damage& damage, int& hits) {
        self = other;
        damage.amount = 9999;
        hits = -1;
        il2::fail("again");
    }));
    b.keep(TakeDamage::after(good, [&](Sosig* self, game::Damage& damage, int& hits, bool ran) {
        good_after += ran;
        CHECK(self == s && damage.amount == 7 && hits == 2);
    }));
    int hits = 1;
    s->TakeDamage({7, nullptr, {}}, hits);
    CHECK(good_before == 1 && good_after == 1 && bad.errors == 2 && good.errors == 0);
    CHECK_EQ(s->_health(), 93.0f);
    CHECK_EQ(hits, 2);
    CHECK_EQ(Bench::last_what, std::string("after Game.Sosig.TakeDamage(Damage, Int32&)"));

    Feature liar{"liar"};
    b.keep(Heal::after(liar, [](Sosig*, float, bool, float& result) {
        result = 77;
        il2::fail("no");
    }));
    s->_health() = 1;
    CHECK_EQ(s->Heal(1), 2.0f);
}

TEST(HookWritesBehindRefTellTheCollector) {
    // The game often gives the address of a field: `TryFriend(out _friend)`.
    Bench b;
    Feature f{"f"}, bad{"bad"};
    Sosig *s = sosig(), *mine = sosig();
    using TryFriend = Hook<Sosig::M::TryFriend>;
    const il2::HookSwitch answer = b.keep(TryFriend::before(f, [&](Sosig*, il2::Ref<Sosig>& friend_out, Flow<bool>& flow) {
        friend_out = mine;
        flow.skip(true);
    }));
    int before = world().barriers;
    Sosig* found = nullptr;
    CHECK(s->TryFriend(found) && found == mine);
    CHECK_EQ(world().barriers, before + 1);

    il2::HookSwitch(answer).set_on(false);
    b.keep(TryFriend::after(bad, [&](Sosig*, il2::Ref<Sosig>& friend_out, bool& result) {
        friend_out = mine;
        result = true;
        il2::fail("no");
    }));
    before = world().barriers;
    CHECK(!s->TryFriend(found) && found == nullptr);
    CHECK_EQ(world().barriers, before + 2);  // his write, and taking it back
}

/// Which lists of parameters an `after` may have: `ran` alone would silently get the result.
template <class M, class F>
constexpr bool refused(F) {
    return Hook<M>::Of::template ran_without_result<F>;
}
template <class F>
auto passed_on(F f) {
    return [f](auto&... all) { f(all...); };
}
static_assert(refused<Sosig::M::Count>([](int, bool) {}));
static_assert(refused<Sosig::M::Name>([](Sosig*, il2::String*, bool) {}));
static_assert(refused<Sosig::M::TryFriend>([](Sosig*, il2::Ref<Sosig>&, bool) {}));
static_assert(!refused<Sosig::M::TryFriend>([](Sosig*, il2::Ref<Sosig>&, bool&) {}));
static_assert(!refused<Sosig::M::TryFriend>([](Sosig*, il2::Ref<Sosig>&, bool&, bool) {}));
static_assert(!refused<Sosig::M::Count>([](int, int&, bool) {}));
static_assert(!refused<Sosig::M::Count>([](int, int) {}));
static_assert(!refused<Sosig::M::Count>([](int) {}));
static_assert(!refused<Sosig::M::Count>([](auto&&...) {}));
static_assert(!refused<Sosig::M::TakeDamage>([](Sosig*, game::Damage&, int&, bool) {}));  // has no result

TEST(HookLetsExceptionsOfTheGameThrough) {
    Bench b;
    Feature f{"f"};
    int before = 0, after = 0;
    b.keep(Hook<Sosig::M::Fail>::before(f, [&](Sosig*) { before++; }));
    b.keep(Hook<Sosig::M::Fail>::after(f, [&](Sosig*) { after++; }));
    try {
        sosig()->Fail();
        CHECK(false);
    } catch (const il2::Error& e) {
        CHECK(e.kind == il2::Error::Kind::Managed);
    }
    CHECK(before == 1 && after == 0 && f.errors == 0);
    CHECK(coop::g_running.feature == nullptr);
}

TEST(HookSwitchesAndFeatureState) {
    Bench b;
    Feature f{"f"}, g{"g"};
    int f_calls = 0, g_calls = 0;
    auto& f_switch = b.keep(Heal::before(f, [&](Sosig*, float, bool) { f_calls++; }));
    b.keep(Heal::before(g, [&](Sosig*, float, bool) { g_calls++; }));
    Sosig* s = sosig();
    s->Heal(1);
    b.switches[0].set_on(false);
    (void)f_switch;
    s->Heal(1);
    CHECK(f_calls == 1 && g_calls == 2);
    g.set_on(false);
    b.switches[0].set_on(true);
    s->Heal(1);
    CHECK(f_calls == 2 && g_calls == 2);
    CHECK_EQ(s->_health(), 3.0f);
}

TEST(HookCallbackMayRegisterAnother) {
    Bench b;
    Feature f{"f"};
    int late = 0;
    bool done = false;
    b.keep(Heal::before(f, [&](Sosig*, float, bool) {
        if (done) return;
        done = true;
        b.keep(Heal::before(f, [&](Sosig*, float, bool) { late++; }, Order::First));
    }));
    sosig()->Heal(1);
    CHECK_EQ(late, 0);
    sosig()->Heal(1);
    CHECK_EQ(late, 1);
}

TEST(HookOriginalSkipsTheCallbacks) {
    Bench b;
    Feature f{"f"};
    int calls = 0;
    b.keep(Heal::before(f, [&](Sosig*, float, bool) { calls++; }));
    Sosig* s = sosig();
    CHECK_EQ(Heal::original(s, 4.0f, false), 4.0f);
    CHECK_EQ(calls, 0);
    CHECK_THROWS(Heal::original(static_cast<Sosig*>(nullptr), 4.0f, false), il2::Error);
}

TEST(HookOriginalTakesAndReturnsWhatTheMethodDoes) {
    Bench b;
    Sosig *s = sosig(), *other = sosig();
    s->_friend() = other;
    il2::Ref<Sosig> found;
    CHECK(Hook<Sosig::M::TryFriend>::original(s, found));
    CHECK(found == other);
    found = s;  // the variable is what counts, not what is in it
    CHECK(!Hook<Sosig::M::TryFriend>::original(other, found));
    CHECK(found == nullptr && s->_friend() == other);
    int hits = 3;
    Hook<Sosig::M::TakeDamage>::original(s, {1, other, {}}, hits);
    CHECK(hits == 4 && seen().last_source == other);
    CHECK_EQ(il2::to_utf8(Hook<Sosig::M::Name>::original(s, il2::new_string("!"))), std::string("sosig!"));

    const il2::Nullable<int> none = Hook<Sosig::M::Wound>::original(s, 0), three = Hook<Sosig::M::Wound>::original(s, 3);
    CHECK(!none && three && *three == 30);

    // An IntPtr is a value, a `byte*` comes and goes as it is.
    void* inside = other;
    CHECK(Hook<Sosig::M::Peek>::original(&inside) == other && Sosig::Peek(&inside) == other);
    char bytes[8];
    CHECK(Hook<Sosig::M::Skip>::original(5, bytes) == bytes + 5 && Sosig::Skip(5, bytes) == bytes + 5);
}

TEST(RawPointersAreFoundInAListOfTypes) {
    const char* types = "System.Byte*,System.Collections.Generic.Dictionary<System.Int32,System.Byte*[]>,System.Int32[,]*,System.IntPtr,System.Byte*&";
    const bool wanted[] = {true, false, true, false, false, false};
    for (int i = 0; i < 6; i++) CHECK_MSG(il2::detail::is_raw_pointer(types, i) == wanted[i], "type %d", i);
    CHECK(!il2::detail::is_raw_pointer("", 0));
}

TEST(HookOnStaticMethod) {
    Bench b;
    Feature f{"f"};
    b.keep(Hook<Sosig::M::Count>::after(f, [](int step, int& result) { result += step * 100; }));
    CHECK_EQ(Sosig::Count(2), 203);
    CHECK_EQ((Hook<Sosig::M::Count>::original(2)), 3);
}

TEST(HookThatCannotBeInstalledSaysWhy) {
    Bench b;
    Feature f{"f"};
    try {
        (void)Hook<Sosig::M::Unhookable>::before(f, [](Sosig*) {});
        CHECK(false);
    } catch (const il2::Error& e) {
        CHECK_EQ(e.text, std::string("Game.Sosig.Unhookable() cannot be hooked: its code is only 8 bytes long"));
    }
    CHECK(!Hook<Sosig::M::Unhookable>::installed());
}

TEST(HookRefusesCodeOfTwoMethods) {
    Bench b;
    Feature f{"f"};
    b.keep(Hook<Sosig::M::Sound>::before(f, [](Sosig*) {}));
    try {
        (void)Hook<Sosig::M::Voice>::before(f, [](Sosig*) {});
        CHECK(false);
    } catch (const il2::Error& e) {
        CHECK_EQ(e.text, std::string("Game.Sosig.Voice() cannot be hooked: its code is also that of Game.Sosig.Sound()"));
    }
}

namespace game {
/// In an assembly that is on the list of what may not be hooked (src/il2/hook.cpp), and in no game.
struct OffLimits : il2::Object {
    IL2_CLASS il2_class = il2::class_slot("NotOurs.dll", "Game", "Anything");
    struct M {
        struct Run {
            using Signature = void(OffLimits*);
            IL2_METHOD slot = {&OffLimits::il2_class, "Run", "", "System.Void", nullptr, 0};
            static constexpr il2::Hookable hookable = il2::Hookable::Yes;
        };
    };
};
/// With one method that is on the list.
struct Nobody : il2::Object {
    IL2_CLASS il2_class = il2::class_slot("Game.dll", "Game", "Nobody");
    struct M {
        struct MayHookThis {
            using Signature = void(Nobody*);
            IL2_METHOD slot = {&Nobody::il2_class, "MayHookThis", "", "System.Void", nullptr, 0};
            static constexpr il2::Hookable hookable = il2::Hookable::Yes;
        };
        struct MayHookThat {
            using Signature = void(Nobody*);
            IL2_METHOD slot = {&Nobody::il2_class, "MayHookThat", "", "System.Void", nullptr, 0};
            static constexpr il2::Hookable hookable = il2::Hookable::Yes;
        };
    };
};
}  // namespace game

TEST(HookRefusesAnAssemblyThatIsOffLimits) {
    Bench b;
    Feature f{"f"};
    try {
        (void)Hook<::game::OffLimits::M::Run>::before(f, [](::game::OffLimits*) {});
        CHECK(false);
    } catch (const il2::Error& e) {
        CHECK_EQ(e.text, std::string("Game.Anything.Run() is off limits"));
    }
}

TEST(HookRefusesAMethodThatIsOffLimits) {
    Bench b;
    Feature f{"f"};
    try {
        (void)Hook<::game::Nobody::M::MayHookThis>::before(f, [](::game::Nobody*) {});
        CHECK(false);
    } catch (const il2::Error& e) {
        CHECK_EQ(e.text, std::string("Game.Nobody.MayHookThis() is off limits"));
    }
    // Its neighbour is not: that one fails only because this game does not have it.
    try {
        (void)Hook<::game::Nobody::M::MayHookThat>::before(f, [](::game::Nobody*) {});
        CHECK(false);
    } catch (const il2::Error& e) {
        CHECK_MSG(e.kind == il2::Error::Kind::MissingSymbol && e.text.find("off limits") == std::string::npos, "%s", e.text.c_str());
    }
}

// ---- delegates

TEST(DelegateCallsTheCallable) {
    Bench b;
    Feature f{"f"};
    int sum = 0;
    auto* action = il2::make_delegate<il2::Action<int>>(f, "count", [&](int v) { sum += v; });
    action->Invoke(4);
    action->Invoke(5);
    CHECK_EQ(sum, 9);
    f.set_on(false);
    action->Invoke(100);
    CHECK_EQ(sum, 9);
    auto* plain = il2::make_delegate<il2::Action<>>(f, "plain", [&] { sum = -1; });
    f.set_on(true);
    plain->Invoke();
    CHECK_EQ(sum, -1);
}

TEST(DelegateErrorsStayInTheFeature) {
    Bench b;
    Feature f{"f"};
    auto* action = il2::make_delegate<il2::Action<int>>(f, "explode", [](int) { il2::fail("bang"); });
    action->Invoke(1);
    CHECK_EQ(f.errors, 1u);
    CHECK_EQ(Bench::last_what, std::string("explode"));
}

TEST(SubscriptionAddsAndRemoves) {
    Bench b;
    Feature f{"f"};
    Sosig* s = sosig();
    int calls = 0;
    auto raise = [&] {
        if (seen().event) static_cast<il2::Action<int>*>(seen().event)->Invoke(1);
    };
    {
        il2::Subscription sub = il2::listen(f, "hurt", s, &Sosig::add_OnHurt, &Sosig::remove_OnHurt, [&](int) { calls++; });
        raise();
        CHECK(sub && calls == 1);
        il2::Object* delegate = seen().event;
        il2::Subscription moved = std::move(sub);
        CHECK(!sub && moved);
        f.set_on(false);
        moved.stop();  // a feature that is off still takes its delegate back
        CHECK(seen().event == nullptr && f.state == Feature::State::Off);
        f.set_on(true);
        static_cast<il2::Action<int>*>(delegate)->Invoke(1);  // somebody kept it: nothing of ours runs
        CHECK_EQ(calls, 1);
    }
    il2::Subscription gone = il2::listen(f, "hurt", s, &Sosig::add_OnHurt, &Sosig::remove_OnHurt, [&](int) { calls++; });
    kill(s);
    gone.stop();  // no call on the destroyed object
    CHECK(seen().event != nullptr && f.errors == 0);
}

TEST(DelegatesAreCalledThroughReflectionToo) {
    Bench b;
    Feature f{"f"};
    int sum = 0;
    auto* action = il2::make_delegate<il2::Action<int>>(f, "count", [&](int v) { sum += v; });
    int five = 5;
    try {
        dynamic_invoke(action, {&five});
    } catch (...) {
        CHECK(false);
    }
    CHECK_EQ(sum, 5);
}

TEST(CallablesLiveToTheEndOfTheirCall) {
    // Heard once: it stops listening, and the collector comes before it is through.
    Bench b;
    Feature f{"f"};
    Sosig* s = sosig();
    auto token = std::make_shared<int>(1);
    long during = 0;
    il2::Subscription once;
    once = il2::listen(f, "once", s, &Sosig::add_OnHurt, &Sosig::remove_OnHurt, [&, token](int) {
        il2::Object* own = seen().event;
        once.stop();
        collect(own);
        for (int i = 0; i < 20; i++) (void)il2::make_delegate<il2::Action<int>>(f, "next", [](int) {});
        during = token.use_count();
    });
    static_cast<il2::Action<int>*>(seen().event)->Invoke(1);
    CHECK(during == 2 && f.errors == 0);
    for (int i = 0; i < 20; i++) (void)il2::make_delegate<il2::Action<int>>(f, "later", [](int) {});
    CHECK_EQ(token.use_count(), 1);
}

TEST(CollectedDelegatesFreeTheirCallables) {
    Bench b;
    Feature f{"f"};
    auto token = std::make_shared<int>(1);
    std::vector<il2::Object*> made;
    for (int i = 0; i < 50; i++) made.push_back(il2::make_delegate<il2::Action<int>>(f, "x", [token](int) {}));
    CHECK_EQ(token.use_count(), 51);
    for (il2::Object* o : made) collect(o);
    for (int i = 0; i < 60; i++) (void)il2::make_delegate<il2::Action<int>>(f, "y", [](int) {});
    CHECK_EQ(token.use_count(), 1);
}
