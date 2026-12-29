// A guest gets back into the run that he has a note about: the whole mod on his side, real sessions on the other.
#include <memory>

#include "base/letters.hpp"
#include "mod/session.hpp"
#include "run.hpp"

using namespace coop;
using namespace coop::mod;
using session::State;
using Step = Reunion::Step;

namespace {

constexpr u64 kRun = 0xABCDEF0123456789;
constexpr net::Endpoint kHome{net::ipv4(10, 0, 0, 2), net::kDefaultPort};

/// Somebody who hosts.
struct Host final : net::SessionListener {
    std::unique_ptr<net::Session> session;
    net::Endpoint at = kHome;
    std::string name = "Hanna";
    letters::Shapes shapes = letters::Shapes::Unsaid;
    int seats = 4;
    u64 version = compat(5);
    std::string text = kVersion;
    u32 build = 20261115;

    void open(net::SimNetwork& net, u64 run) {
        net::SessionConfig c;
        c.me = {.name = name, .version = text, .game_build = build, .compat = version, .content_hash = 0, .install_id = 900};
        c.me.shapes = shapes;
        c.max_players = seats;
        session = net::Session::host(net.open_at(at), c, *this);
        session->set_run(run);
    }
    bool has_him() const { return session && session->peers().size() > 1; }
};

/// The headset of the guest, and up to two others.
struct Day {
    TestLog log;
    Run r;
    Host hanna, other;
    std::vector<std::string> told;
    static inline std::vector<std::string> shown;

    explicit Day(const std::string& name, bool noted = true) : r("reunion-" + name) {
        write_all(r.folder / "mod/coop.cfg", "name=Ayse\nlast_host=10.0.0.44\n");
        if (noted) note({});
        start();
    }
    void note(const std::function<void(Note&)>& change) {
        Note n;
        n.run = kRun;
        n.names = {"Hanna"};
        n.addresses = {kHome};
        n.world = {1, 2, 3};
        n.place = "Habs";
        n.players = 2;
        if (change) change(n);
        const std::vector<u8> bytes = encode({n});
        write_all(r.folder / "inside/coop-runs.bin", std::string(bytes.begin(), bytes.end()));
    }
    void start() {
        r.start();
        g_app.toast = [](const char*, const char* text) { shown.push_back(text); };  // as the panel gets it: the log has it without what sets the names apart
        r.player++;
        told.clear();
    }
    void frame() {
        r.frame();
        for (Host* h : {&hanna, &other}) {
            if (!h->session) continue;
            h->session->receive(r.net.now);
            h->session->flush(r.net.now);
            if (h->session->finished()) h->session.reset();
        }
        for (std::string& text : std::exchange(shown, {})) check_message(told.emplace_back(std::move(text)));
    }
    static void check_message(const std::string& text) { CHECK_MSG(panel::width(text, 1) <= 40, "too long for a message: %s", text.c_str()); }
    template <class Done>
    bool until(double seconds, Done&& done) {
        for (const double end = r.net.now + seconds; r.net.now < end;) {
            frame();
            if (done()) return true;
        }
        return false;
    }
    void run(double seconds) {
        until(seconds, [] { return false; });
    }
    bool reaches(Step step, double seconds) {
        return until(seconds, [&] { return r.mod->reunion().step() == step; });
    }
    Step step() const { return r.mod->reunion().step(); }
    int times(std::string_view part) const {
        return int(std::count_if(told.begin(), told.end(), [&](const std::string& s) { return s.find(part) != s.npos; }));
    }
};

constexpr const char* kSoon = "Hanna goes on with your run. You come along in 5 seconds.";
constexpr const char* kWaits = "You come along as soon as Hanna goes on with your run.";

}  // namespace

TEST(Reunion_TheHostIsThereFirst) {
    Day d("host-first");
    d.hanna.open(d.r.net, kRun);
    REQUIRE(d.reaches(Step::Soon, 1));
    CHECK(d.times(kSoon) == 1 && d.r.mod->reunion().host().text == "Hanna");
    const double told_at = d.r.net.now;
    REQUIRE(d.until(7, [&] { return d.r.state() == State::Connected; }));
    CHECK_IN_RANGE(d.r.net.now - told_at, 4.9, 5.4);
    CHECK(session::joined_for() == kRun && d.step() == Step::Joining);
    CHECK(settings().text(key::kLastHost) == "10.0.0.44");  // that is the one that he has typed
    CHECK(d.times("as soon as") == 0);
    d.run(5);
    CHECK(d.hanna.has_him() && d.r.state() == State::Connected);
}

TEST(Reunion_TheGuestIsThereFirst) {
    Day d("guest-first");
    d.run(3.5);
    CHECK(d.step() == Step::Looking && d.told.empty());
    d.run(60);
    CHECK_EQ(d.times(kWaits), 1);  // once
    CHECK_EQ(d.told.size(), size_t(1));
    d.hanna.open(d.r.net, kRun);
    REQUIRE(d.until(9, [&] { return d.r.state() == State::Connected; }));
    CHECK_EQ(d.times(kSoon), 1);
}

/// The run is saved while they play, and the next evening it goes on; all in one start of his game.
TEST(Reunion_SavedAndOnAgain) {
    Day d("saved");
    d.hanna.open(d.r.net, kRun);
    REQUIRE(d.until(9, [&] { return d.r.state() == State::Connected; }));
    d.run(70);
    d.hanna.session->leave(true);
    REQUIRE(d.until(1, [&] { return d.r.state() == State::Idle; }));
    CHECK_EQ(d.times("The host has saved the run. Your things are saved too."), 1);
    CHECK(session::joined_for() == 0);
    d.run(10);
    CHECK(d.step() == Step::Looking && d.times(kWaits) == 1);
    d.hanna.open(d.r.net, kRun);
    REQUIRE(d.until(9, [&] { return d.r.state() == State::Connected; }));
    CHECK_EQ(d.times(kSoon), 2);
}

/// Only into that run, and he reads it once when the host plays something else.
TEST(Reunion_SomethingElse) {
    Day d("else");
    d.hanna.open(d.r.net, 5);
    REQUIRE(d.reaches(Step::Elsewhere, 1));
    d.run(30);
    CHECK(d.r.state() == State::Idle && d.times("Hanna is there, but not in your run.") == 1 && d.told.size() == 1);
    d.hanna.session->set_run(0);
    d.run(5);
    CHECK(d.step() == Step::Elsewhere);
    // Somebody whom he does not know: nothing.
    d.hanna.session->leave();
    d.other.at = {net::ipv4(10, 0, 0, 3), net::kDefaultPort};
    d.other.name = "Stranger";
    d.other.open(d.r.net, 5);
    d.run(12);
    CHECK(d.step() == Step::Looking && d.times("Stranger") == 0 && d.r.state() == State::Idle);
    // The run goes on at an address that is not in the note: the broadcast finds it.
    d.other.session->set_run(kRun);
    REQUIRE(d.until(9, [&] { return d.r.state() == State::Connected; }));
    d.run(0.5);
    CHECK(d.other.has_him() && d.times("Stranger goes on with your run.") == 1);
}

/// Two machines can go on with the same run. The one that has worked before is the host's.
TEST(Reunion_TwoWithTheSameRun) {
    Day d("two");
    d.other.at = {net::ipv4(10, 0, 0, 3), net::kDefaultPort};
    d.other.name = "Bob";
    d.r.player = 0;
    d.other.open(d.r.net, kRun);
    d.hanna.open(d.r.net, kRun);
    d.r.player = 9;
    REQUIRE(d.until(9, [&] { return d.r.state() == State::Connected; }));
    d.run(0.5);
    CHECK(d.hanna.has_him() && !d.other.has_him());
}

/// The one whom he does not know answers first. In the five seconds he hears of the other one, and that is the host.
TEST(Reunion_TheOneWhomHeDoesNotKnowAnswersFirst) {
    for (const bool later : {false, true}) {
        Day d(later ? "two-later" : "two-stranger-first", false);
        const net::Endpoint hers{net::ipv4(10, 0, 0, 3), net::kDefaultPort};
        d.note([&](Note& n) { n.addresses = {hers}; });
        d.start();
        d.other.name = "Bob";
        d.other.open(d.r.net, kRun);
        d.hanna.at = hers;
        if (!later) d.hanna.open(d.r.net, kRun);
        const double begun = d.r.net.now;
        REQUIRE(d.until(14, [&] {
            if (later && !d.hanna.session && d.r.net.now > begun + 2) d.hanna.open(d.r.net, kRun);
            return d.r.state() == State::Connected;
        }));
        d.run(0.5);
        CHECK_MSG(d.hanna.has_him() && !d.other.has_him(), "%d", later);
    }
}

/// No broadcast reaches the host: his addresses do, also the second one.
TEST(Reunion_AtOneOfHisAddresses) {
    for (const u16 port : {net::kDefaultPort, u16(48000)}) {
        Day d("list-" + std::to_string(port), false);
        const net::Endpoint far{net::ipv4(100, 64, 7, 7), port};
        d.note([&](Note& n) { n.addresses.push_back(far); });
        d.start();
        d.hanna.at = far;
        d.r.net.set_deaf_to_broadcasts(far.address);
        d.hanna.open(d.r.net, kRun);
        REQUIRE(d.until(9, [&] { return d.r.state() == State::Connected; }));
        d.run(0.5);
        CHECK(d.hanna.has_him());
    }
}

TEST(Reunion_AnotherVersion) {
    struct Case {
        u64 compat;
        const char* text;
        u32 build;
        const char* sentence;
    };
    const Case cases[] = {{1, "0.9.9", 20261115, "Hanna has mod 0.9.9, you have "},
                          {1, kVersion, 20261221, "Hanna has version 20261221 of the game, you have 20261115."},
                          {1, kVersion, 20261115, "Hanna has another build of mod "}};
    for (const Case& c : cases) {
        Day d("version");
        d.hanna.version = c.compat;
        d.hanna.text = c.text;
        d.hanna.build = c.build;
        d.hanna.open(d.r.net, kRun);
        REQUIRE(d.reaches(Step::OtherVersion, 1));
        d.run(20);
        CHECK_MSG(d.times(c.sentence) == 1 && d.told.size() == 1 && d.r.state() == State::Idle, "%s: %s", c.sentence, d.told.empty() ? "nothing" : d.told[0].c_str());
    }
}

TEST(Reunion_NoRoom) {
    Day d("full");
    d.hanna.seats = 2;
    d.hanna.open(d.r.net, kRun);
    struct Third final : net::SessionListener {
    } third;
    net::SessionConfig c;
    c.me.compat = compat(5);
    d.r.player = 0;
    d.r.other.session = net::Session::join(d.r.net.open_at({net::ipv4(10, 0, 0, 9), 40000}), kHome, c, d.r.other);
    d.run(1);
    d.r.player = 9;
    REQUIRE(d.reaches(Step::Full, 1));
    d.run(10);
    CHECK(d.times("Hanna goes on with your run, but there is no room.") == 1 && d.told.size() == 1);
    d.r.other.session->leave();
    REQUIRE(d.until(12, [&] { return d.r.state() == State::Connected; }));
}

/// The seconds begin when he can read it, and stand still while he looks at the panel. Neither for ever.
TEST(Reunion_TheNoticeIsOne) {
    const auto until_he_goes = [](Day& d, auto&& each_frame) {
        d.hanna.open(d.r.net, kRun);
        REQUIRE(d.reaches(Step::Soon, 1));
        const double told_at = d.r.net.now;
        REQUIRE(d.until(90, [&] {
            each_frame(d.r.net.now - told_at);
            return d.r.state() != State::Idle;
        }));
        return d.r.net.now - told_at;
    };
    {
        Day d("notice-messages");
        const double took = until_he_goes(d, [&](double t) { d.r.mod->sees(t < 6, false); });
        CHECK_IN_RANGE(took, 10.9, 11.5);
    }
    {
        Day d("notice-stuck");
        const double took = until_he_goes(d, [&](double) { d.r.mod->sees(true, false); });
        CHECK_IN_RANGE(took, 14.9, 15.5);
    }
    {
        Day d("notice-panel");
        const double took = until_he_goes(d, [&](double t) {
            d.r.mod->sees(false, t > 2 && t < 20);
            const double left = d.r.mod->reunion().seconds();
            if (t > 3 && t < 19) CHECK_IN_RANGE(left, 2.8, 3.2);
        });
        CHECK_IN_RANGE(took, 22.9, 23.5);
    }
    {
        Day d("notice-panel-stays");
        const double took = until_he_goes(d, [&](double) { d.r.mod->sees(false, true); });
        CHECK_IN_RANGE(took, 34.9, 35.5);
    }
}

TEST(Reunion_StopAndWaitAgain) {
    Day d("stop");
    d.hanna.open(d.r.net, kRun);
    REQUIRE(d.reaches(Step::Soon, 1));
    d.run(2);
    d.r.mod->reunion().stop();
    d.run(20);
    CHECK(d.step() == Step::Stopped && d.r.state() == State::Idle && !d.hanna.has_him());
    d.r.mod->reunion().start_again();
    REQUIRE(d.until(9, [&] { return d.r.state() == State::Connected; }));
    // And after the next start of the game nobody remembers it.
    session::leave();
    d.run(1);
    CHECK(d.step() == Step::Stopped);
    d.start();
    REQUIRE(d.until(9, [&] { return d.r.state() == State::Connected; }));
}

/// Whoever has gone himself is left alone; whoever was put out because his run has begun or the host has gone elsewhere is not.
TEST(Reunion_AfterHeHasLeft) {
    {
        Day d("left");
        d.hanna.open(d.r.net, kRun);
        REQUIRE(d.until(9, [&] { return d.r.state() == State::Connected; }));
        session::leave();
        d.run(20);
        CHECK(d.r.state() == State::Idle && d.step() == Step::Stopped && !d.hanna.has_him());
    }
    Day e("left-waiting");
    e.hanna.open(e.r.net, kRun);
    REQUIRE(e.until(9, [&] { return e.r.state() == State::Connected; }));
    e.run(61);
    session::leave_like(session::Leave::Waits, "You have begun a run of your own.");
    e.r.own_run = true;
    e.run(20);
    CHECK(e.r.state() == State::Idle && e.step() == Step::Resting && !e.hanna.has_him());
    e.r.own_run = false;
    REQUIRE(e.until(9, [&] { return e.r.state() == State::Connected; }));
}

/// His host is lost, he opens a game himself in that level, plays it to its end and quits there. He has gone by himself, although nobody was his host in that moment.
/// A game of his own about something else does not count.
TEST(Reunion_AfterHeHasHostedOnInThatRun) {
    for (const bool in_that_run : {true, false}) {
        Day d("hosted-on");
        d.run(0.1);
        session::host();
        d.run(0.5);
        REQUIRE(d.r.state() == State::Hosting);
        session::plays(in_that_run ? kRun : kRun + 1);
        d.hanna.open(d.r.net, kRun);
        d.run(5);
        session::leave();
        d.run(12);
        CHECK_MSG(d.hanna.has_him() == !in_that_run && (d.step() == Step::Stopped) == in_that_run, "%d", in_that_run);
    }
}

TEST(Reunion_NotNow) {
    Day d("not-now");
    d.hanna.open(d.r.net, kRun);
    d.r.own_run = true;
    d.run(12);
    CHECK(d.step() == Step::Resting && d.told.empty());
    d.r.own_run = false;
    d.r.excuse = "Continue your game first.";
    d.run(12);
    CHECK(d.step() == Step::Resting && d.told.empty());
    d.r.excuse.clear();
    REQUIRE(d.reaches(Step::Soon, 2));
    d.run(3);
    d.r.own_run = true;  // he begins one in the last seconds
    d.run(12);
    CHECK(d.step() == Step::Resting && d.r.state() == State::Idle && !d.hanna.has_him());
    d.r.own_run = false;
    REQUIRE(d.reaches(Step::Soon, 2));
    CHECK_EQ(d.times(kSoon), 2);  // he reads it again
}

/// The host goes in the five seconds, or does not answer any more: no noise about it.
TEST(Reunion_TheHostIsGoneAgain) {
    Day d("gone");
    d.hanna.open(d.r.net, kRun);
    REQUIRE(d.reaches(Step::Soon, 1));
    d.hanna.session->set_run(5);
    d.run(12);
    CHECK(d.step() == Step::Elsewhere && d.r.state() == State::Idle);
    d.hanna.session->set_run(kRun);
    REQUIRE(d.reaches(Step::Soon, 3));
    d.run(4.5);
    d.told.clear();
    d.r.net.cut(kHome.address, true, true);
    REQUIRE(d.until(2, [&] { return d.r.state() == State::Connecting; }));
    CHECK_EQ(session::joined_for(), kRun);
    REQUIRE(d.until(12, [&] { return d.r.state() == State::Idle; }));
    d.run(1);
    CHECK(d.told.empty() && d.r.mod->session()->problem().empty());
    d.run(10);
    CHECK(d.step() == Step::Looking);
}

/// Three games that end at once, and he is left in peace.
TEST(Reunion_ThreeTries) {
    {
        Day d("three");
        int tries = 0;
        for (int i = 0; i < 6; i++) {
            d.hanna.open(d.r.net, kRun);
            if (!d.until(12, [&] { return d.r.state() == State::Connected; })) break;
            tries++;
            d.run(5);
            d.hanna.session->leave();
            d.run(8);
        }
        CHECK(tries == 3 && d.step() == Step::Stopped);
    }
    // Games that last do not count.
    Day e("three-good");
    for (int i = 0; i < 4; i++) {
        e.hanna.open(e.r.net, kRun);
        REQUIRE(e.until(12, [&] { return e.r.state() == State::Connected; }));
        e.run(61);
        e.hanna.session->leave();
        e.run(8);
    }
}

TEST(Reunion_NotWanted) {
    {
        Day d("kicked");
        d.hanna.open(d.r.net, kRun);
        REQUIRE(d.until(9, [&] { return d.r.state() == State::Connected; }));
        d.run(1);
        d.hanna.session->kick(1);
        d.run(1);
        CHECK(session::noted() == nullptr && d.step() == Step::None && d.r.state() == State::Idle);
        d.start();
        CHECK(session::noted() == nullptr);  // for good
    }
    {
        // She has removed him from another game than that run, to which he has come by hand: that counts as well.
        Day d("kicked-by-hand");
        d.hanna.open(d.r.net, 0);
        session::join("10.0.0.2");
        REQUIRE(d.until(3, [&] { return d.r.state() == State::Connected; }));
        d.run(1);
        d.hanna.session->kick(1);
        d.run(1);
        CHECK(session::noted() == nullptr && d.r.state() == State::Idle);
    }
    {
        // Somebody else has, and what he plays with her is no business of that one.
        Day d("kicked-elsewhere");
        d.other.at = {net::ipv4(10, 0, 0, 3), net::kDefaultPort};
        d.other.open(d.r.net, 0);
        session::join("10.0.0.3");
        REQUIRE(d.until(3, [&] { return d.r.state() == State::Connected; }));
        d.run(1);
        d.other.session->kick(1);
        d.run(1);
        CHECK(session::noted() && d.r.state() == State::Idle);
        session::join("10.0.0.3");  // and once more at the door
        d.run(3);
        CHECK(session::noted() && d.r.state() == State::Idle);
        d.hanna.open(d.r.net, kRun);
        REQUIRE(d.until(12, [&] { return d.r.state() == State::Connected; }));
        d.run(0.5);
        CHECK(d.hanna.has_him());
    }
    Day d("closed");
    d.hanna.open(d.r.net, kRun);
    REQUIRE(d.reaches(Step::Soon, 1));
    REQUIRE(d.until(6, [&] { return d.r.mod->reunion().seconds() < 0.05; }));
    d.hanna.session->set_open(false);
    d.run(20);
    CHECK(d.step() == Step::Stopped && d.times("lets nobody in") == 0);
}

/// What the feature "scene" wants to find again belongs to the profile that is played, and goes with it.
TEST(Reunion_WhatIsKeptIsTheProfiles) {
    Day d("kept");
    REQUIRE(session::kept() && session::kept()->empty());
    session::keep({1, 2});
    d.r.profile = 1;
    CHECK(session::kept() && session::kept()->empty());
    session::keep({3});
    d.r.profile = -1;
    CHECK(session::kept() == nullptr);
    session::keep({4});
    d.r.profile = 0;
    CHECK(session::kept() && *session::kept() == std::vector<u8>({1, 2}));
    d.r.mod->forget_profile(0);
    CHECK(session::kept()->empty() && session::noted() == nullptr);
    d.r.profile = 1;
    CHECK(*session::kept() == std::vector<u8>({3}));
}

TEST(Reunion_AnotherProfile) {
    Day d("profile");
    d.hanna.open(d.r.net, kRun);
    for (const int other : {1, 2, -1}) {
        d.r.profile = other;
        d.run(8);
        CHECK(d.step() == Step::None && d.r.state() == State::Idle && session::noted() == nullptr);
    }
    d.r.profile = 0;
    REQUIRE(d.reaches(Step::Soon, 2));
    d.r.mod->forget_profile(1);
    CHECK(session::noted());
    d.r.mod->forget_profile(0);
    d.run(10);
    CHECK(d.step() == Step::None && d.r.state() == State::Idle);
}

/// He is called there as the note has it, and as he calls himself when he answers: each with the shapes of its Chinese signs.
TEST(Reunion_TheHostInHisShapes) {
    using letters::Shapes;
    Day d("shapes", false);
    d.note([](Note& n) { n.names = {"田中直樹"}, n.shapes = {Shapes::Japan}; });
    d.start();
    REQUIRE(d.until(40, [&] { return d.times("as soon as") == 1; }));
    CHECK_EQ(d.told.back(), "You come along as soon as " + letters::alone("田中直樹", Shapes::Japan) + " goes on with your run.");
    CHECK(d.r.mod->reunion().host() == (letters::Name{"田中直樹", Shapes::Japan}));
    d.hanna.name = "直子";
    d.hanna.shapes = Shapes::Taiwan;
    d.hanna.open(d.r.net, kRun);
    REQUIRE(d.reaches(Step::Soon, 3));
    CHECK_EQ(d.told.back(), letters::alone("直子", Shapes::Taiwan) + " goes on with your run. You come along in 5 seconds.");
    REQUIRE(d.until(7, [&] { return d.r.state() == State::Connected; }));
    CHECK_EQ(settings().text(key::kRecent), std::string("10.0.0.2 直子#taiwan"));
    CHECK(d.r.mod->recent_hosts()[0].called() == (letters::Name{"直子", Shapes::Taiwan}));
}

/// A host's own note leads to nobody.
TEST(Reunion_NotForTheHostHimself) {
    Day d("host", false);
    d.note([](Note& n) {
        n.hosted = true;
        n.names = {"محمد 7", "Bob"};
        n.shapes = {letters::Shapes::Korea, letters::Shapes::Unsaid};
    });
    d.start();
    d.hanna.open(d.r.net, kRun);
    d.r.own_run = true;
    d.run(5);
    CHECK(d.step() == Step::None && d.told.empty());
    d.r.own_run = false;
    d.run(30);
    CHECK(d.r.state() == State::Idle && d.told == std::vector<std::string>{"Your run with " + letters::alone("محمد 7", letters::Shapes::Korea) + " was cut off. The co-op panel goes on with it."});
    // He reads it also when he presses "Host" before anything else.
    d.start();
    session::host();
    d.run(2);
    CHECK(d.r.state() == State::Hosting && d.times("was cut off") == 1);
    session::leave();
    d.run(1);

    // He goes on with it, as the host.
    CHECK(d.r.mod->go_on().empty());
    REQUIRE(d.r.set_out.size() == 1);
    CHECK((d.r.set_out[0] == std::vector<u8>{1, 2, 3}));
    d.r.stays_because = "Your game lacks something.";
    CHECK_EQ(d.r.mod->go_on(), d.r.stays_because);
    d.r.own_run = true;
    CHECK(d.r.mod->go_on() == "You are in the middle of a run of your own." && d.r.set_out.size() == 2);
    d.r.own_run = false;
    d.r.excuse = "Wait until the scene is loaded.";
    CHECK_EQ(d.r.mod->go_on(), d.r.excuse);
    d.r.excuse.clear();
    session::forget(kRun + 1);
    CHECK(session::noted());
    session::forget(kRun);
    CHECK(session::noted() == nullptr && d.r.mod->go_on() == "That run is over.");
}

TEST(Reunion_WithoutTheHost) {
    Day d("alone");
    d.run(0.1);
    CHECK(d.r.mod->go_on().empty() && d.r.set_out.size() == 1);
    d.hanna.open(d.r.net, kRun);
    d.run(10);
    CHECK(d.step() == Step::Stopped && d.r.state() == State::Idle);  // nobody takes him out of it on his way there
    d.r.mod->reunion().start_again();
    REQUIRE(d.reaches(Step::Soon, 2));

    d.note([](Note& n) { n.world.clear(); });
    d.start();
    CHECK(d.r.mod->go_on() == "This version of the mod cannot go on with that run." && d.r.set_out.size() == 1);
}

/// What the mod adds to a note: who was there, where the host is, in which profile.
TEST(Mod_NotesARun) {
    TestLog log;
    Run r("mod-notes");
    write_all(r.folder / "mod/coop.cfg", "name=Hanna\n");
    r.start();
    r.player = 1;
    r.profile = 2;
    session::host();
    r.frame();
    r.other.about = {7, 0};
    r.friend_joins();
    r.run(1);
    Note n;
    n.run = 5;
    n.hosted = true;
    n.stage = 1;
    n.world = {9};
    session::note(n);
    REQUIRE(session::noted());
    CHECK(session::noted()->names == std::vector<std::string>{"Ayse"} && session::noted()->profile == 2 && session::noted()->addresses.empty());
    CHECK(session::noted()->when > 1'700'000'000);
    CHECK_EQ(session::lasting_id(1), u64(77));
    r.other.session->rename("Zoë", letters::Shapes::Taiwan);
    r.run(0.5);
    CHECK(session::noted()->names == std::vector<std::string>{"Zoë"} && session::noted()->called(0).shapes == letters::Shapes::Taiwan);
    CHECK(session::noted()->about == std::vector<std::string>{std::string("\7\0", 2)});
    r.other.session->tell_host(std::vector<u8>{8});
    r.run(0.5);
    session::note(n);
    CHECK(session::noted()->about == std::vector<std::string>{"\10"});
    // He goes, and the run goes on: he was in it all the same.
    r.other.session->leave();
    r.run(0.5);
    n.stage = 2;
    session::note(n);
    CHECK(session::noted()->names == std::vector<std::string>{"Zoë"} && session::noted()->about == std::vector<std::string>{"\10"} && session::noted()->stage == 2);
    CHECK(session::noted()->called(0) == (letters::Name{"Zoë", letters::Shapes::Taiwan}));
    // Another run: nobody of the old one.
    n.run = 6;
    session::note(n);
    CHECK(session::noted()->names.empty());
    r.profile = -1;
    n.run = 7;
    session::note(n);
    CHECK(session::noted() == nullptr && r.said("nobody knows which profile"));
}

TEST(Mod_NotesTheHostOfARun) {
    TestLog log;
    Day d("noted-host", false);
    d.hanna.open(d.r.net, kRun);
    const net::Endpoint wifi{net::ipv4(192, 168, 1, 20), net::kDefaultPort};
    d.hanna.session->set_addresses(std::array{wifi});
    d.r.about = {1, 2};
    session::join("10.0.0.2");
    REQUIRE(d.until(3, [&] { return d.r.state() == State::Connected; }));
    REQUIRE(d.until(1, [&] { return d.hanna.has_him(); }));
    CHECK(d.hanna.session->peers()[1].about == (std::vector<u8>{1, 2}));
    d.r.about = {3};
    REQUIRE(d.until(1.5, [&] { return d.hanna.session->peers()[1].about == std::vector<u8>{3}; }));
    Note n;
    n.run = kRun;
    session::note(n);
    REQUIRE(session::noted());
    CHECK((session::noted()->addresses == std::vector<net::Endpoint>{kHome, wifi} && session::noted()->names == std::vector<std::string>{"Hanna"}));
    CHECK(session::noted()->about == std::vector<std::string>{""});
    CHECK_EQ(session::joined_for(), 0u);
    d.hanna.session->rename("Captain");
    d.run(0.5);
    CHECK(session::noted()->names == std::vector<std::string>{"Captain"});

    // At another address the next time: the old ones are kept behind it.
    d.hanna.session->leave();
    d.run(1);
    d.hanna.at = {net::ipv4(10, 0, 0, 5), net::kDefaultPort};
    d.hanna.name = "Captain";
    d.hanna.open(d.r.net, kRun);
    REQUIRE(d.until(12, [&] { return d.r.state() == State::Connected; }));
    session::note(n);
    CHECK((session::noted()->addresses == std::vector<net::Endpoint>{d.hanna.at, kHome, wifi} && session::noted()->names == std::vector<std::string>{"Captain"}));

    // She is lost, and he hosts on in that level: she is the host of the run all the same, and to be found where she was.
    session::leave();
    d.run(1);
    session::host();
    d.run(0.5);
    REQUIRE(d.r.state() == State::Hosting);
    n.stage = 1;
    session::note(n);
    CHECK(session::noted()->stage == 1 && !session::noted()->hosted);
    CHECK((session::noted()->addresses == std::vector<net::Endpoint>{d.hanna.at, kHome, wifi} && session::noted()->names == std::vector<std::string>{"Captain"}));
}

/// The copy of the saves comes before the first game of a start, or earlier when the game is about to take a run out of them. Once.
TEST(Mod_SavesAreCopiedOnce) {
    TestLog log;
    Run r("mod-copy");
    r.start();
    r.player = 1;
    r.frame();
    session::copy_saves();
    CHECK_EQ(files::numbered(r.folder / "mod/coop-saves").size(), size_t(1));
    write_all(r.folder / "SaveData/Profile0/Economy.json.gz", "less");
    session::copy_saves();
    session::host();
    r.frame();
    CHECK(session::state() == State::Hosting && files::numbered(r.folder / "mod/coop-saves").size() == 1);
    CHECK(files::exists(r.folder / "inside/coop-install.cfg"));

    write_all(r.folder / "SaveData/Profile0/footlong.base/PlayerHubState.json.gz", "his things");
    write_all(r.folder / "SaveData/Profile0/footlong.base/Experience.json.gz", "42");
    session::settle_saves();
    r.frame();
    CHECK(r.said("saves: 2 files are on the disk"));
    CHECK(read_all(r.folder / "SaveData/Profile0/footlong.base/PlayerHubState.json.gz") == "his things");
}
