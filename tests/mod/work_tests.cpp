// The work queue: order, budget, nothing starves, and jobs die with their world.
#include "helpers.hpp"
#include "il2/error.hpp"
#include "mod/work_queue.hpp"
#include "net/random.hpp"

using namespace coop;
using namespace coop::mod;
using work::Lives;

namespace {

struct Bench {
    TestClock clock;
    TestLog log;
    WorkQueue queue;
    Feature items{"items"}, bodies{"bodies"};
    std::string order;  // a letter per step

    /// A job of `steps` steps that take `ms` each.
    JobId job(char letter, float urgency, int steps = 1, double ms = 1, Lives lives = Lives::World) {
        return queue.add(items, "build", urgency,
                         [this, letter, ms, left = steps]() mutable {
                             order += letter;
                             TestClock::now += ms / 1000;
                             return --left == 0;
                         },
                         lives);
    }
    /// Between two whole milliseconds, so that rounding does not decide: 1.5 is enough for two steps of one.
    void frame(double budget_ms = 1.5) {
        TestClock::now += 0.0139;
        queue.run(budget_ms / 1000);
    }
};

}  // namespace

TEST(Work_TheMostUrgentFirstWithinTheBudget) {
    Bench b;
    b.job('c', -3);
    b.job('a', 5, 3);
    b.job('b', 0);
    b.frame();
    CHECK_EQ(b.order, std::string("aa"));
    b.frame();
    CHECK_EQ(b.order, std::string("aaab"));
    b.frame();
    CHECK_EQ(b.order, std::string("aaabc"));
    CHECK_EQ(b.queue.waiting(), size_t(0));
}

TEST(Work_AtLeastOneStepInEveryFrame) {
    Bench b;
    b.job('a', 0, 2, 9);
    b.job('b', 0, 1, 9);
    b.queue.run(0);
    CHECK_EQ(b.order, std::string("a"));
    b.queue.run(-1);
    CHECK_EQ(b.order, std::string("aa"));
    b.frame();
    CHECK_EQ(b.order, std::string("aab"));
    CHECK_EQ(TestLog::count("one step of items: build took 9.0 ms"), 1);  // once in ten seconds
}

TEST(Work_MoreWhileTheScreenIsBlack) {
    Bench b;
    for (int i = 0; i < 20; i++) b.job('x', 0);
    b.frame(11.5);
    CHECK_EQ(b.order.size(), size_t(12));
}

TEST(Work_AJobThatOnlyWaitsDoesNotEatTheBudget) {
    Bench b;
    int asked = 0;
    bool loaded = false;
    b.queue.add(b.items, "load", 100, [&] { asked++; return loaded; }, Lives::World);
    b.job('a', 0, 4);
    b.frame();
    CHECK_EQ(asked, 1);
    CHECK_EQ(b.order, std::string("aa"));
    b.frame();
    CHECK_EQ(asked, 2);
    loaded = true;
    b.frame();
    CHECK(asked == 3 && b.queue.waiting() == 0);
}

TEST(Work_NothingStarves) {
    Bench b;
    const JobId far = b.job('f', -20);  // a hundred metres away
    int frames = 0;
    while (b.queue.pending(far) && frames < 72 * 60) {
        b.job('n', 0);  // every frame more than fits, all of it near
        b.job('n', 0);
        b.job('n', 0);
        b.frame();
        frames++;
    }
    // It waits for what was there before it could catch up, but not for ever.
    CHECK_MSG(frames > 72 * 10 && frames < 72 * 60, "done after %d frames", frames);
}

TEST(Work_UrgencyCanChange) {
    Bench b;
    b.job('a', 1);
    const JobId id = b.job('b', 0);
    b.queue.set_urgency(id, 2);
    b.queue.set_urgency(12345, 9);
    b.frame(0.5);
    CHECK_EQ(b.order, std::string("b"));
    b.job('c', std::nanf(""));
    b.job('d', INFINITY);
    for (int i = 0; i < 3; i++) b.frame(0.5);
    CHECK_EQ(b.order, std::string("bacd"));
}

TEST(Work_JobsDieWithTheirWorld) {
    Bench b;
    const JobId world = b.job('w', 0), session = b.job('s', 0, 1, 1, Lives::Session), game = b.job('g', 0, 1, 1, Lives::Game);
    b.queue.end(Lives::World);
    CHECK(!b.queue.pending(world) && b.queue.pending(session) && b.queue.pending(game));
    b.queue.end(Lives::Session);
    CHECK(!b.queue.pending(session) && b.queue.pending(game));
    b.frame(100);
    CHECK_EQ(b.order, std::string("g"));
}

TEST(Work_AnErrorEndsTheJobOnly) {
    Bench b;
    g_guard_callbacks = {[](Feature&, const char*, const char*) {}, [](Feature&) {}};
    const JobId bad = b.queue.add(b.items, "bad", 5, []() -> bool { throw il2::Error(il2::Error::Kind::Other, "no"); }, Lives::World);
    b.job('a', 0);
    b.frame();
    CHECK(!b.queue.pending(bad) && b.items.errors == 1);
    CHECK_EQ(b.order, std::string("a"));

    b.job('b', 0);  // a feature that is switched off
    b.queue.add(b.bodies, "body", -1, [&] { b.order += 'B'; return true; }, Lives::World);
    b.items.set_on(false);
    b.frame();
    CHECK_EQ(b.order, std::string("aB"));
    CHECK_EQ(b.queue.waiting(), size_t(0));

    b.job('c', 0);
    b.queue.forget(b.items);
    CHECK_EQ(b.queue.waiting(), size_t(0));
    g_guard_callbacks = {};
}

TEST(Work_StepsMayChangeTheQueue) {
    Bench b;
    JobId self = 0;
    int ran = 0;
    // Adds so many jobs that the list moves in memory, then ends its own world.
    self = b.queue.add(b.items, "busy", 5, [&] {
        for (int i = 0; i < 100; i++) b.job('x', 9);
        b.queue.end(Lives::World);
        b.queue.cancel(self);
        ran++;
        return false;
    }, Lives::World);
    b.frame();
    CHECK(ran == 1 && !b.queue.pending(self) && b.queue.waiting() == 0);
    b.frame();
    CHECK(ran == 1 && b.order.empty());
}

TEST(Work_ThePublicFunctions) {
    TestClock clock;
    Feature f{"doors"};
    int ran = 0;
    JobId id = work::add(f, "close", 0, [&] { ran++; return true; });
    CHECK(id != 0 && work::pending(id));
    work::cancel(id);
    CHECK(id == 0 && !work::pending(id));
    id = work::add(f, "close", 0, [&] { ran++; return true; });
    work::set_urgency(id, 3);
    work_queue().run(0.002);
    CHECK(ran == 1 && !work::pending(id));
    CHECK_EQ(work::add(f, "nothing", 0, nullptr), JobId(0));
}
