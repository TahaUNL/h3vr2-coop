// The journal with real crashes: every run is a process of its own that ends in the way its name says.
#include <csignal>
#include <cstdlib>
#include <thread>

#include "child.hpp"
#include "helpers.hpp"
#include "mod/journal.hpp"
#include "mod/log_file.hpp"

#if defined(_WIN32)
#include <windows.h>
#else
#include <csetjmp>
#include <unistd.h>
#endif

using namespace coop;
using namespace coop::mod;
using Verdict = Journal::Verdict;

namespace {

constexpr u64 kThisVersion = 1;
LogFile g_log;
volatile int* volatile g_nowhere = nullptr;

volatile int g_depth = 1 << 30;  // more than any stack holds, but no compiler can know that
int endless(int depth) {
    volatile char room[2000];
    room[depth % 2000] = char(depth);
    return depth >= g_depth ? 0 : endless(depth + 1) + room[depth % 2000];
}

/// An exception that nobody may catch: std::terminate, abort.
void promise(void (*f)()) noexcept { f(); }

std::string option(const char* name) {
    const char* value = testing::option(name);
    return value ? value : "";
}

/// What a run of the game is: open, say who runs, work, end as `mode` says.
void live_and_end(const std::string& mode, const std::string& folder) {
#if defined(_WIN32)
    // No window and no report, whatever happens.
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#endif
    static Feature mod{"mod"}, items{"items"}, bodies{"bodies"};
    static Journal journal;
    if (mode == "before") {  // somebody handled crashes already
#if defined(_WIN32)
        SetUnhandledExceptionFilter([](EXCEPTION_POINTERS*) -> LONG { ExitProcess(77); });
#else
        struct sigaction action {};
        action.sa_sigaction = [](int, siginfo_t* info, void*) { _exit(info->si_addr == nullptr ? 77 : 78); };
        action.sa_flags = SA_SIGINFO | SA_ONSTACK;
        sigaction(SIGSEGV, &action, nullptr);
#endif
    }
#if !defined(_WIN32)
    static sigjmp_buf back;
    if (mode == "survived") {  // and it was no reason to end
        struct sigaction action {};
        action.sa_handler = [](int) { siglongjmp(back, 1); };
        sigaction(SIGSEGV, &action, nullptr);
    }
#endif
    if (!journal.open(folder + "/journal.bin", kThisVersion)) std::exit(50);
    g_log.open(folder + "/logs");
    journal.watch([] { g_log.flush_in_a_crash(); });
    journal.runs("mod");
    for (Feature* f : {&items, &bodies}) {
        if (journal.verdict(f->name) == Verdict::Run || journal.verdict(f->name) == Verdict::GoesOn) journal.runs(f->name);
        else f->set_on(false);
    }
    g_log.write(log::Level::Info, "the last line before " + mode);
    journal.alive();

    auto crash = [] { *g_nowhere = 1; };
    if (mode == "outside") crash();
#if !defined(_WIN32)
    if (mode.starts_with("survived")) {
        for (int i = 0; i < 2; i++) {  // the second time it has to be noticed again
            if (sigsetjmp(back, 1) == 0) guard(items, "update", crash);
            g_running = {};
            if (!journal.alive() || journal.alive()) std::exit(51);
        }
        std::exit(0);
    }
#endif
    if (mode == "closed") {
        journal.closed();
        crash();
    }
    if (mode.starts_with("proven")) journal.proven();
    if (mode.starts_with("well") || mode == "minutes-items") journal.played(mode.starts_with("well") ? 400 : 200);
    if (mode.starts_with("long")) journal.played(4000);
    if (mode.starts_with("began")) journal.played(4000), journal.begins_anew(), journal.played(20);
    guard(mod, "frame", [&] {
        *journal.at_work() = journal.runs("bodies");
        if (mode == "killed" || mode == "proven-killed") {
            write_all(folder + "/ready", "");
            std::this_thread::sleep_for(std::chrono::seconds(20));
        }
        guard(bodies, "late", [&] {
            if (mode == "bodies") crash();
        });
        guard(items, "update", [&] {
            if (mode == "before" || mode.ends_with("items")) crash();
            if (mode == "abort") promise([] { throw 5; });
            if (mode == "overflow") g_nowhere = reinterpret_cast<volatile int*>(intptr_t(endless(0)));
            if (mode == "thread") std::thread(crash).join();
        });
        *journal.at_work() = 0;
    });
    journal.closed();
    std::exit(0);
}

}  // namespace

/// Does nothing when the tests run as usual.
TEST(Child_Life) {
    if (const std::string mode = option("child"); !mode.empty() && !mode.starts_with("whole")) live_and_end(mode, option("folder"));
}

namespace {

struct Runs {
    TestFolder folder;
    explicit Runs(const std::string& name) : folder(name) {}

    Ended run(const std::string& mode) {
        std::filesystem::remove(folder / "ready");
        const bool is_killed = mode.ends_with("killed");
        const Ended ended = run_child(mode, folder.path, is_killed ? std::function<bool()>([&] { return std::filesystem::exists(folder / "ready"); }) : nullptr);
        CHECK(ended.started);
        CHECK_MSG(ended.code != 50, "%s: no journal", mode.c_str());
        return ended;
    }
    /// The same as run(), and says who will be left off in the next one.
    std::string verdict_after(const std::string& mode) {
        run(mode);
        return verdict();
    }
    /// Looks at a copy, so that looking is no start of the game.
    std::string verdict(u64 identity = kThisVersion) {
        std::filesystem::copy_file(folder / "journal.bin", folder / "copy.bin", std::filesystem::copy_options::overwrite_existing);
        Journal copy;
        CHECK(copy.open(folder / "copy.bin", identity));
        crash = copy.last_crash();
        hung = copy.last_at_work();
        std::string out;
        for (const char* name : {"mod", "items", "bodies"}) {
            const Verdict v = copy.verdict(name);
            if (v != Verdict::Run) out += std::string(out.empty() ? "" : " ") + name + (v == Verdict::Off ? " off" : v == Verdict::GoesOn ? " goes on" : " once");
        }
        return out;
    }
    std::optional<Journal::Crash> crash;
    std::string hung;
};

}  // namespace

TEST(Journal_FindsWhoWasAtWork) {
    Runs r("journal-guard");
    CHECK(r.run("items").badly);
    CHECK_EQ(r.verdict(), std::string("items once"));
    REQUIRE(r.crash.has_value());
    CHECK_EQ(r.crash->feature, std::string("items"));
    CHECK_EQ(r.crash->what, std::string("update"));
    CHECK_EQ(r.crash->around, std::string("mod: frame"));
    CHECK(r.crash->cause.find(" at 0x0 in the program+0x") != std::string::npos);
    CHECK(r.crash->text().find("at work: items: update (inside mod: frame)") != std::string::npos);
    // The line that was still in memory is on the disk.
    std::string log;
    for (const auto& file : std::filesystem::directory_iterator(r.folder / "logs")) log += read_all(file.path().string());
    CHECK_MSG(log.find("the last line before items") != std::string::npos, "%s", log.c_str());
}

TEST(Journal_OtherWaysToCrash) {
    for (const std::string mode : {"abort", "overflow"}) {
        Runs r("journal-" + mode);
        const Ended ended = r.run(mode);
        CHECK_MSG(ended.badly, "%s: exit code %d", mode.c_str(), ended.code);
        CHECK_EQ(r.verdict(), std::string("items once"));
    }
}

TEST(Journal_WhatIsNoCrashOfAFeature) {
    Runs outside("journal-outside");
    CHECK(outside.run("outside").badly);
    CHECK_EQ(outside.verdict(), std::string());
    CHECK(outside.crash && outside.crash->feature.empty());

    // The main thread was in a guard, but it was not the one that crashed.
    Runs thread("journal-thread");
    CHECK(thread.run("thread").badly);
    CHECK_EQ(thread.verdict(), std::string());
    CHECK(thread.crash && thread.crash->feature.empty());

    Runs killed("journal-killed");
    CHECK(killed.run("killed").badly);
    CHECK_EQ(killed.verdict(), std::string());
    CHECK(!killed.crash);
    CHECK_EQ(killed.hung, std::string("bodies"));

    Runs fine("journal-fine");
    CHECK(!fine.run("fine").badly);
    CHECK_EQ(fine.verdict(), std::string());
    CHECK(!fine.crash && fine.hung.empty());

    Runs closed("journal-closed");
    CHECK(closed.run("closed").badly);
    CHECK_EQ(closed.verdict(), std::string());
    CHECK(!closed.crash && closed.hung.empty());
}

TEST(Journal_TheOldHandlerStillGetsTheCrash) {
    Runs r("journal-before");
    const Ended ended = r.run("before");
    CHECK_EQ(ended.code, 77);  // it has ended the process, and saw the same address
    CHECK_EQ(r.verdict(), std::string("items once"));
}

#if !defined(_WIN32)
TEST(Journal_ACrashThatEndsNothingDoesNotCount) {
    Runs r("journal-survived");
    const Ended ended = r.run("survived");
    CHECK_MSG(!ended.badly && ended.code == 0, "exit code %d", ended.code);
    CHECK_EQ(r.verdict(), std::string());
    CHECK(!r.crash);
}
#endif

TEST(Journal_OffOnceThenOnAgain) {
    Runs r("journal-once");
    CHECK_EQ(r.verdict_after("items"), std::string("items once"));
    CHECK_EQ(r.verdict_after("items"), std::string());  // it was off, so nothing happened; on again
    CHECK(!r.crash);
    CHECK_EQ(r.verdict_after("items"), std::string("items off"));  // twice in a row
    for (int i = 0; i < 3; i++) CHECK_EQ(r.verdict_after("fine"), std::string("items off"));  // for good
    {
        Journal journal;  // a start in which the player switches it on
        REQUIRE(journal.open(r.folder / "journal.bin", kThisVersion));
        CHECK(journal.verdict("items") == Verdict::Off);
        journal.forgive("items");
        CHECK(journal.verdict("items") == Verdict::Run);
        journal.closed();
    }
    CHECK_EQ(r.verdict(), std::string());
    CHECK_EQ(r.verdict_after("items"), std::string("items once"));  // from the beginning
}

TEST(Journal_AGoodSessionMakesItAsGoodAsNew) {
    Runs r("journal-proven");
    r.run("items");
    r.run("fine");     // off
    r.run("fine");     // on, but nobody has played
    CHECK_EQ(r.verdict_after("items"), std::string("items off"));

    Runs s("journal-proven-2");
    s.run("items");
    s.run("fine");
    s.run("proven");   // on, and played for a while
    CHECK_EQ(s.verdict_after("items"), std::string("items once"));

    Runs t("journal-proven-3");
    t.run("items");
    t.run("proven");   // played for a while, but it was off: says nothing about it
    CHECK_EQ(t.verdict_after("items"), std::string("items off"));

    Runs u("journal-proven-4");
    u.run("items");
    u.run("fine");
    CHECK_EQ(u.verdict_after("proven-items"), std::string("items off"));  // it was on both times and crashed both times
}

TEST(Journal_TheFirstCrashAfterAGoodEveningSpoilsNoOther) {
    // Six hours of play, and one crash: it goes on, for without it the next evening would be none.
    Runs r("journal-evening");
    CHECK_EQ(r.verdict_after("long-items"), std::string("items goes on"));
    CHECK(r.crash && r.crash->feature == "items");
    CHECK_EQ(r.verdict_after("fine"), std::string());

    // Again in the next run, soon: it stays off as always.
    Runs s("journal-evening-2");
    CHECK_EQ(s.verdict_after("well-items"), std::string("items goes on"));
    CHECK_EQ(s.verdict_after("well-items"), std::string("items off"));
    CHECK_EQ(s.verdict_after("fine"), std::string("items off"));

    // Right at the start of the next one, too.
    Runs t("journal-evening-3");
    CHECK_EQ(t.verdict_after("long-items"), std::string("items goes on"));
    CHECK_EQ(t.verdict_after("items"), std::string("items off"));

    // An hour of play between the two: the one before is long ago.
    Runs u("journal-evening-4");
    CHECK_EQ(u.verdict_after("well-items"), std::string("items goes on"));
    CHECK_EQ(u.verdict_after("long-items"), std::string("items goes on"));

    // It worked for a few minutes only, or a game with others had just begun after a long time alone: that can come again every time.
    Runs v("journal-evening-5");
    CHECK_EQ(v.verdict_after("minutes-items"), std::string("items once"));
    Runs w("journal-evening-6");
    CHECK_EQ(w.verdict_after("began-items"), std::string("items once"));
}

TEST(Journal_TwoFeaturesAreCountedApart) {
    Runs r("journal-two");
    CHECK_EQ(r.verdict_after("items"), std::string("items once"));
    CHECK_EQ(r.verdict_after("bodies"), std::string("bodies once"));
    CHECK_EQ(r.verdict_after("items"), std::string("items off"));
    CHECK_EQ(r.verdict_after("bodies"), std::string("items off bodies off"));
}

TEST(Journal_AnotherVersionStartsWithACleanSheet) {
    Runs r("journal-version");
    r.run("items");
    CHECK_EQ(r.verdict(kThisVersion + 1), std::string());
    CHECK(r.crash && r.crash->feature == "items");  // but it is told what happened
}

TEST(Journal_ADamagedFileIsNoTrouble) {
    Runs r("journal-damaged");
    r.run("items");
    const std::string good = read_all(r.folder / "journal.bin");
    for (int i = 0; i < 200; i++) {
        std::string bad = good;
        for (int n = 0; n < 1 + i / 10; n++) bad[size_t((i * 7919 + n * 104729) % int(bad.size()))] = char(i * 31 + n);
        if (i % 5 == 0) bad.resize(size_t(i * 17));
        write_all(r.folder / "journal.bin", bad);
        r.verdict();
        if (r.crash) r.crash->text();
    }
    write_all(r.folder / "journal.bin", std::string(4096, '\xff'));
    CHECK_EQ(r.verdict(), std::string());
    CHECK(!r.crash && r.hung.empty());
}

TEST(Journal_WithoutAFileNothingIsRemembered) {
    TestFolder folder("journal-nowhere");
    Journal journal;
    CHECK(!journal.open(folder / "no/such/folder/journal.bin", kThisVersion));
    CHECK(journal.verdict("items") == Verdict::Run && !journal.last_crash());
    CHECK(journal.runs("items") == 1 && journal.forgive("items") == 1);
    *journal.at_work() = 1;
    journal.proven();
    CHECK(!journal.alive());
    journal.closed();
}
