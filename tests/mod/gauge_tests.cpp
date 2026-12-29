// The line about how busy the headset is: what it says, what it leaves out, and that whoever has no answer is asked once and never again.
#include <limits>
#include <map>
#include <stdexcept>

#include "child.hpp"
#include "mod/gauge.hpp"
#include "run.hpp"

using namespace coop;
using namespace coop::mod;
using Asked = Headset::Asked;
using session::State;

namespace {

/// A headset that says what it is told to. Whatever is not in `says` it does not know.
struct Fake {
    std::map<Asked, std::optional<float>> says{{Asked::Cpu, 0.45f}, {Asked::BusiestCore, 0.48f}, {Asked::Gpu, 0.91f}, {Asked::AppCpu, 0.0098f}, {Asked::AppGpu, 0.0121f}};
    std::optional<i32> dropped;
    std::optional<float> cpu_mhz, gpu_mhz;
    const char* throws = "";  // who
    int questions = 0, numbers = 0, clocks = 0;

    void may_throw(const char* who) const {
        if (std::string(throws) == who) throw std::runtime_error("there is no OVRPlugin");
    }
    Headset headset() {
        return {.knows = [this](Asked what) { return questions++, may_throw("knows"), says.contains(what) || (what == Asked::Dropped && dropped); },
                .number = [this](Asked what) { return numbers++, may_throw("number"), says.at(what); },
                .count = [this](Asked) { return numbers++, may_throw("count"), dropped; },
                .cpu_clock = [this] { return clocks++, may_throw("clock"), cpu_mhz; },
                .gpu_clock = [this] { return clocks++, gpu_mhz; }};
    }
};

/// Ten seconds of 72 pictures each, with a question in each of them. What it has said about itself.
std::string ten_seconds(Gauge& gauge, double& now, const std::function<void(int second)>& before = {}) {
    std::string told;
    for (int second = 0; second < 10; second++) {
        if (before) before(second);
        for (int i = 0; i < 72; i++) gauge.frame(1 / 72.0, false);
        now += 1;
        if (!gauge.due(now)) continue;
        try {
            if (const char* text = gauge.ask(now)) told += text + std::string("|");
        } catch (const std::exception& e) {
            told += std::string("threw: ") + e.what() + "|";
        }
    }
    return told;
}
/// Over how many seconds a line goes.
double length(const std::string& line) {
    const size_t at = line.find(" in ");
    return at == line.npos ? 0 : std::stod(line.substr(at + 4));
}
constexpr const char* kSilent = "it does not say how busy it is, and is not asked again|";
constexpr const char* kNothing = "it knows how busy it is, and has said nothing in ten questions. From now on it is asked every ten seconds|";
constexpr const char* kFrames = "frames 720 in 10.0 s, late 0, longest 14 ms";

}  // namespace

TEST(Gauge_TheMiddleAndTheHighest) {
    Fake fake;
    fake.cpu_mhz = 1920.0f, fake.gpu_mhz = 545.0f, fake.dropped = 57;
    Gauge gauge(fake.headset());
    double now = 100;
    // One second of ten is something else, wherever it comes.
    CHECK_EQ(ten_seconds(gauge, now, [&](int second) {
                 fake.says[Asked::Cpu] = second == 3 ? 0.80f : 0.45f;
                 fake.says[Asked::Gpu] = second == 0 ? 0.99f : 0.91f;
                 fake.says[Asked::AppGpu] = second == 9 ? 0.0199f : 0.0121f;
                 fake.says[Asked::AppCpu] = second == 5 ? 0.0012f : 0.0098f;
                 fake.cpu_mhz = second == 6 ? 2054.4f : 1920.0f;
                 if (second == 4) fake.dropped = 58;
             }),
             std::string());
    CHECK_EQ(gauge.line(), std::string("CPU 1920 MHz (most 2054), 45 % (most 80), busiest core 48 % (most 48); GPU 545 MHz (most 545), 91 % (most 99); app 9.8 ms CPU (most 9.8), "
                                       "12.1 ms GPU (most 19.9); ") + kFrames + "; dropped 1, its count 58");
    CHECK_EQ(gauge.line(), std::string());  // it has told all of it
    fake.says[Asked::AppGpu] = 0.0121f;
    ten_seconds(gauge, now);
    CHECK_EQ(gauge.line(), std::string("CPU 1920 MHz (most 1920), 45 % (most 45), busiest core 48 % (most 48); GPU 545 MHz (most 545), 91 % (most 91); app 9.8 ms CPU (most 9.8), "
                                       "12.1 ms GPU (most 12.1); ") + kFrames + "; dropped 0, its count 58");
    CHECK_EQ(fake.questions, 6);  // which numbers there are does not change
    CHECK_EQ(fake.numbers, 20 * 6);
}

TEST(Gauge_WhatItDoesNotSayIsLeftOut) {
    // Each number for itself, and each one that is missing.
    const std::map<Asked, std::string> alone{{Asked::Cpu, "CPU 45 % (most 45); "}, {Asked::BusiestCore, "CPU busiest core 48 % (most 48); "}, {Asked::Gpu, "GPU 91 % (most 91); "},
                                             {Asked::AppCpu, "app 9.8 ms CPU (most 9.8); "}, {Asked::AppGpu, "app 12.1 ms GPU (most 12.1); "}};
    for (const auto& [what, text] : alone) {
        Fake fake;
        std::erase_if(fake.says, [&](const auto& one) { return one.first != what; });
        Gauge gauge(fake.headset());
        double now = 0;
        CHECK_EQ(ten_seconds(gauge, now), std::string());
        CHECK_EQ(gauge.line(), text + kFrames);
        CHECK_EQ(fake.numbers, 10);
    }
    // It knows them, and has nothing to say for a while: that is no zero. The seconds in which it speaks count.
    Fake fake;
    fake.dropped = 3;
    Gauge gauge(fake.headset());
    double now = 0;
    const auto all = fake.says;
    CHECK_EQ(ten_seconds(gauge, now, [&](int second) {
                 for (auto& [what, value] : fake.says) value = second < 7 ? std::nullopt : all.at(what);
                 fake.dropped = second < 7 ? std::nullopt : std::optional<i32>(3);
             }),
             std::string());
    CHECK(gauge.line().starts_with("CPU 45 % (most 45), busiest core"));
    for (auto& [what, value] : fake.says) value.reset();
    fake.dropped.reset();
    CHECK_EQ(ten_seconds(gauge, now), std::string(kNothing));
    CHECK_EQ(gauge.line(), std::string(kFrames));
}

/// The library clears its numbers before every picture. Whatever it does not get then is a zero, and one that it has not got ends what it asks for: all behind it are zeros too.
TEST(Gauge_AZeroIsNoAnswer) {
    Fake fake;
    for (auto& [what, value] : fake.says) value = 0.0f;
    fake.dropped = 0;
    Gauge gauge(fake.headset());
    double now = 0;
    ten_seconds(gauge, now);
    CHECK_EQ(gauge.line(), std::string(kFrames));

    Fake other;
    other.dropped = 0;  // it has dropped nothing: that one is a number
    Gauge now_and_then(other.headset());
    ten_seconds(now_and_then, now, [&](int second) {
        other.says[Asked::Gpu] = second % 3 ? 0.0f : second == 3 ? 0.97f : 0.91f;
        other.says[Asked::AppGpu] = second < 8 ? 0.0f : 0.0121f;
    });
    CHECK_EQ(now_and_then.line(), std::string("CPU 45 % (most 45), busiest core 48 % (most 48); GPU 91 % (most 97); app 9.8 ms CPU (most 9.8), 12.1 ms GPU (most 12.1); ") + kFrames +
                                      "; dropped 0, its count 0");
}

/// It says that it knows them all, and then there is none. The log says why they are missing, and it is asked once for each line: it can still come to it.
TEST(Gauge_WhoKnowsThemAndSaysNone) {
    Fake fake;
    const auto all = fake.says;
    for (auto& [what, value] : fake.says) value.reset();
    Gauge gauge(fake.headset());
    double now = 0;
    CHECK_EQ(ten_seconds(gauge, now), std::string(kNothing));
    CHECK_EQ(fake.numbers, 10 * 5);
    CHECK_EQ(gauge.line(), std::string(kFrames));
    for (int i = 0; i < 6; i++) CHECK_EQ(ten_seconds(gauge, now), std::string());
    CHECK_EQ(fake.numbers, (10 + 6) * 5);
    fake.says = all;
    ten_seconds(gauge, now);
    gauge.line();
    fake.numbers = 0;
    ten_seconds(gauge, now);
    CHECK(gauge.line().starts_with("CPU 45 % (most 45), busiest core 48 % (most 48); GPU 91 %"));
    CHECK_EQ(fake.numbers, 10 * 5);
}

TEST(Gauge_WhoIsSilentIsNotAskedAgain) {
    for (const bool there : {true, false}) {  // a library that knows nothing, and none at all
        Fake fake;
        fake.says.clear();
        fake.cpu_mhz = 1920.0f;
        Gauge gauge(there ? fake.headset() : Headset{.cpu_clock = [&fake] { return fake.clocks++, fake.cpu_mhz; }});
        double now = 0;
        CHECK_EQ(ten_seconds(gauge, now), std::string(kSilent));
        CHECK_EQ(gauge.line(), std::string("CPU 1920 MHz (most 1920); ") + kFrames);
        CHECK_EQ(ten_seconds(gauge, now), std::string());
        gauge.line();
        CHECK_EQ(fake.questions, there ? 6 : 0);
        CHECK_EQ(fake.numbers, 0);
        CHECK_EQ(fake.clocks, 20 + (there ? 1 : 0));  // the file of the other clock is not there, and nobody looks for it again
        fake.cpu_mhz = 0.0f;                          // asleep, or a file that says nothing now
        ten_seconds(gauge, now);
        CHECK_EQ(gauge.line(), std::string(kFrames));
        fake.cpu_mhz = 1382.0f;
        ten_seconds(gauge, now);
        CHECK_EQ(gauge.line(), std::string("CPU 1382 MHz (most 1382); ") + kFrames);
    }
}

TEST(Gauge_WhatIsNoNumberEndsIt) {
    constexpr float kNaN = std::numeric_limits<float>::quiet_NaN(), kInf = std::numeric_limits<float>::infinity();
    for (const float nonsense : {kNaN, kInf, -kInf, -0.01f, 3e9f}) {
        Fake fake;
        Gauge gauge(fake.headset());
        double now = 0;
        CHECK_EQ(ten_seconds(gauge, now, [&](int second) {
                     if (second == 4) fake.says[Asked::Gpu] = nonsense;
                 }),
                 std::string("it has said something that is no number, and is not asked again|"));
        CHECK_EQ(fake.numbers, 4 * 5 + 3);
        CHECK(gauge.line().find("GPU 91 % (most 91)") != std::string::npos);  // what it has said before was right
        CHECK_EQ(ten_seconds(gauge, now), std::string());
        CHECK_EQ(gauge.line(), std::string(kFrames));

        fake.cpu_mhz = nonsense;
        Gauge with_a_bad_file(fake.headset());
        ten_seconds(with_a_bad_file, now);
        CHECK_EQ(fake.clocks, 2 + 2);
    }
}

TEST(Gauge_WhatThrowsIsNotAskedAgain) {
    for (const std::string who : {"knows", "number", "count", "clock"})
        for (const int when : {0, 6}) {
            Fake fake;
            fake.cpu_mhz = 1920.0f, fake.dropped = 0;
            Gauge gauge(fake.headset());
            double now = 0;
            const std::string told = ten_seconds(gauge, now, [&](int second) {
                if (second == when) fake.throws = who.c_str();
            });
            const bool never = who == "knows" && when > 0;  // by then it has been asked that already
            CHECK_EQ(told, std::string(never ? "" : "threw: there is no OVRPlugin|"));
            gauge.line();
            const int before = fake.numbers;
            CHECK_EQ(ten_seconds(gauge, now), std::string());
            const std::string line = gauge.line();
            // Whoever has not thrown goes on.
            CHECK_EQ(line.find("GPU 91 %") != std::string::npos, never || who == "clock");
            CHECK_EQ(fake.numbers > before, never || who == "clock");
            CHECK_EQ(line.find("CPU 1920 MHz") != std::string::npos, who != "clock");
            CHECK(line.find(kFrames) != std::string::npos);
        }
}

TEST(Gauge_LateFrames) {
    Gauge gauge;
    for (int i = 0; i < 400; i++) gauge.frame(1 / 72.0, false);
    gauge.frame(0.0205, false);  // one that is not in time for the next picture, but for the one after that
    gauge.frame(0.0215, false);
    gauge.frame(0.041, false);
    gauge.frame(1.7, true);  // a load
    gauge.frame(8, false);   // the headset lay on the table
    CHECK_EQ(gauge.line(), std::string("frames 403 in 5.6 s, late 2, longest 41 ms"));
    gauge.frame(0.041, false);
    gauge.begin();
    CHECK_EQ(gauge.line(), std::string());
    // Too short to be laid beside the others: it waits for the next line, and nothing of it is lost.
    for (int i = 0; i < 350; i++) gauge.frame(1 / 72.0, false);
    CHECK_EQ(gauge.line(), std::string());
    gauge.frame(0.2, false);
    CHECK_EQ(gauge.line(), std::string("frames 351 in 5.1 s, late 1, longest 200 ms"));
}

TEST(Gauge_TheCountOfTheDropped) {
    Fake fake;
    fake.says.clear();
    fake.dropped = 57;
    Gauge gauge(fake.headset());
    double now = 0;
    const auto line = [&](int count) {
        ten_seconds(gauge, now, [&](int second) {
            if (second == 5) fake.dropped = count;
        });
        const std::string text = gauge.line();
        return text.substr(text.find("; ") + 2);
    };
    CHECK_EQ(line(57), std::string("dropped 0, its count 57"));
    CHECK_EQ(line(60), std::string("dropped 3, its count 60"));
    CHECK_EQ(line(2), std::string("dropped 2, its count 2"));  // the headset has begun to count anew
    gauge.begin();
    CHECK_EQ(line(3), std::string("dropped 1, its count 3"));
    // One answer that it has not got between others: nothing begins anew.
    ten_seconds(gauge, now, [&](int second) { fake.dropped = second == 4 ? 0 : 3; });
    CHECK(gauge.line().ends_with("; dropped 0, its count 3"));
    ten_seconds(gauge, now, [&](int second) { fake.dropped = second < 4 ? 3 : second < 6 ? 0 : 1; });  // and here something does
    CHECK(gauge.line().ends_with("; dropped 1, its count 1"));
    fake.dropped = -3;
    CHECK_EQ(ten_seconds(gauge, now), std::string("it has said something that is no number, and is not asked again|"));
}

/// What the headset drops while it is dark or lies on the table nobody has seen, and what is asked right behind that is still answered with what was before.
TEST(Gauge_WhatNobodyHasSeen) {
    for (const std::string how : {"dark", "table", "scene"}) {
        Fake fake;
        fake.dropped = 10;
        Gauge gauge(fake.headset());
        double now = 0;
        ten_seconds(gauge, now, [&](int second) {
            if (second == 7) fake.dropped = 12;
        });
        if (how == "scene") gauge.line();
        const float before = *fake.says[Asked::Gpu];
        fake.says[Asked::Gpu] = 0.99f;  // of the load
        if (how == "dark") gauge.frame(1 / 72.0, true), fake.dropped = 700;
        if (how == "table") gauge.frame(1800, false);
        if (how == "scene") gauge.begin(), fake.dropped = 700;
        now += 20;
        // In the first picture behind it.
        gauge.frame(1 / 72.0, false);
        if (gauge.due(now)) gauge.ask(now);
        fake.dropped = 700, fake.says[Asked::Gpu] = before;
        ten_seconds(gauge, now, [&](int second) {
            if (second == 5) fake.dropped = 701;
        });
        const std::string line = gauge.line();
        CHECK_MSG(line.ends_with(how == "scene" ? "; dropped 1, its count 701" : "; dropped 3, its count 701") && line.find("GPU 91 % (most 91)") != std::string::npos, "%s: %s", how.c_str(), line.c_str());
    }
}

// ---- in the mod

namespace {

struct Evening : Run {
    Fake fake;
    explicit Evening(const std::string& name, const std::string& settings = "log=debug\n") : Run(name) {
        write_all(folder / "mod/coop.cfg", settings);
        fake.cpu_mhz = 1920.0f;
        headset = fake.headset();
        place = "sandbox", enemies = 4;
    }
    void begins() {
        start();
        REQUIRE(begun);
        player = 1;
    }
};

}  // namespace

TEST(Gauge_AloneAndWithAFriend) {
    Evening r("gauge-evening");
    r.begins();
    r.run(35);
    std::vector<std::string> lines = r.lines("headset: ");
    REQUIRE(lines.size() == 3);
    for (const std::string& line : lines) {
        CHECK_MSG(line.starts_with("headset: sandbox, alone, enemies 4; CPU 1920 MHz (most 1920), 45 % (most 45), busiest core 48 % (most 48); GPU 91 % (most 91); app 9.8 ms CPU"), "%s", line.c_str());
        CHECK_MSG(line.find(" in 10.0 s, late 0, longest 14 ms") != std::string::npos || line.find(" in 9.9 s, late 0, longest 14 ms") != std::string::npos, "%s", line.c_str());
    }
    CHECK(r.said("registry: ") == false);  // that is for those who are together

    r.android.clear();
    session::host();
    r.run(10.2);
    lines = r.lines("headset: ");
    REQUIRE(lines.size() == 1);
    CHECK_MSG(lines[0].starts_with("headset: sandbox, host, players 1; CPU"), "%s", lines[0].c_str());
    CHECK(r.said("registry: "));
    r.friend_joins();
    r.run(1);
    REQUIRE(session::players().size() == 2);
    r.android.clear();
    r.place = "level";
    r.player = 2;  // another scene
    r.run(10);
    lines = r.lines("headset: ");
    REQUIRE(lines.size() == 1);
    CHECK_MSG(lines[0].starts_with("headset: level, host, players 2; CPU"), "%s", lines[0].c_str());
    // Of the hub, and of the time in which nobody was there, nothing is in it.
    CHECK_MSG(lines[0].find(" in 8.") != std::string::npos || lines[0].find(" in 9.") != std::string::npos, "%s", lines[0].c_str());

    r.android.clear();
    r.black = true;
    r.run(10);
    CHECK(r.lines("headset: ").size() <= 1);
    r.android.clear();
    const int asked = r.fake.numbers;
    r.run(10);
    CHECK(r.lines("headset: ").empty() && r.fake.numbers == asked);  // nobody sees anything, and it takes as long as it takes
}

/// Through a door into the next one: a line holds one scene and no more, and if that was too short it comes with the next.
TEST(Gauge_ANewScene) {
    Evening r("gauge-scene");
    r.fake.dropped = 10;
    r.place = "hub";
    r.begins();
    r.run(10.2);
    REQUIRE(r.lines("headset: hub").size() == 1);
    const auto through_the_door = [&](double after, const char* to) {
        r.run(after);
        r.android.clear();
        r.place = to;
        r.player++;
        *r.fake.dropped += 700;
        r.run(10 - after);
        return r.lines("headset: ");
    };
    std::vector<std::string> lines = through_the_door(3, "level");
    REQUIRE(lines.size() == 1);
    CHECK_MSG(lines[0].starts_with("headset: level, alone") && length(lines[0]) > 6.5 && length(lines[0]) <= 7 && lines[0].ends_with("late 0, longest 14 ms; dropped 0, its count 710"), "%s", lines[0].c_str());
    lines = through_the_door(8, "hub");
    CHECK(lines.empty());
    r.run(10);
    lines = r.lines("headset: ");
    REQUIRE(lines.size() == 1);
    CHECK_MSG(lines[0].starts_with("headset: hub, alone") && length(lines[0]) > 11.5 && length(lines[0]) <= 12 && lines[0].ends_with("late 0, longest 14 ms; dropped 0, its count 1410"), "%s", lines[0].c_str());
}

/// A load, and he lies down for a while: nothing of it is a late picture, not the one with which it ends either, and nothing that was dropped meanwhile is told.
TEST(Gauge_OutOfTheDark) {
    Evening r("gauge-dark");
    r.fake.dropped = 10;
    r.place = "level";
    r.begins();
    r.run(10.2);
    r.android.clear();
    r.black = true;
    r.run(1);
    r.fake.dropped = 700;
    r.black = false;
    r.frame(2.5);
    r.run(20);
    r.fake.dropped = 1600;
    r.frame(1800);
    r.run(20);
    const std::vector<std::string> lines = r.lines("headset: ");
    CHECK(lines.size() >= 3);
    for (const std::string& line : lines) CHECK_MSG(line.find("late 0, longest 14 ms; dropped 0, its count ") != std::string::npos, "%s", line.c_str());
}

/// Whoever has lost his host is not alone: half of the world stands still around him, and the others are still in his level.
TEST(Gauge_WhileHeWaitsForTheHost) {
    Evening r("gauge-back");
    r.place = "level";
    r.begins();
    r.frame();
    net::SessionConfig c;
    c.me.name = "Bob";
    c.me.compat = compat(5);
    r.other.session = net::Session::host(r.net.open_at({net::ipv4(10, 0, 0, 2), net::kDefaultPort}), c, r.other);
    session::join("10.0.0.2");
    r.run(12);
    REQUIRE(r.state() == State::Connected);
    CHECK_EQ(r.lines("headset: level, guest, players 2; CPU").size(), size_t(1));

    r.net.cut(net::ipv4(10, 0, 0, 2), true, true);
    r.run(5);
    r.android.clear();
    r.run(65);
    REQUIRE(r.state() == State::Connected);
    std::vector<std::string> lines = r.lines("headset: ");
    CHECK(lines.size() >= 6);
    for (const std::string& line : lines) CHECK_MSG(line.starts_with("headset: level, waits for the host; CPU"), "%s", line.c_str());

    // The host has given him up, and he looks for a way back.
    r.net.cut(net::ipv4(10, 0, 0, 2), false, false);
    for (int i = 0; i < 300 && r.state() != State::Reconnecting; i++) r.frame();
    r.net.cut(net::ipv4(10, 0, 0, 2), true, true);
    REQUIRE(r.state() == State::Reconnecting);
    r.android.clear();
    r.run(25);
    REQUIRE(r.state() == State::Reconnecting);
    lines = r.lines("headset: ");
    CHECK(lines.size() >= 2);
    for (const std::string& line : lines) CHECK_MSG(line.starts_with("headset: level, waits for the host, enemies 4; CPU"), "%s", line.c_str());

    session::leave();
    r.run(1);
    r.android.clear();
    r.run(12);
    CHECK_EQ(r.lines("headset: level, alone, enemies 4; CPU").size(), size_t(1));
}

TEST(Gauge_OnlyInTheLongLog) {
    for (const std::string settings : {"", "log=info\n", "alone=off\nlog=debug\n"}) {
        Evening r("gauge-short", settings);
        r.begins();
        r.run(25);
        CHECK_MSG(r.fake.questions == 0 && r.fake.clocks == 0 && r.lines("headset: ").empty() && !r.said("ms a frame"), "%s", settings.c_str());
        const bool sleeps = settings.starts_with("alone=off");
        CHECK_EQ(app::asleep(), sleeps);
        session::host();
        r.run(sleeps ? 25 : 61);  // the short log has its numbers once a minute
        CHECK_EQ(r.lines("headset: ").size(), size_t(sleeps ? 2 : 0));
        CHECK_EQ(r.fake.questions, sleeps ? 6 : 0);
        CHECK(r.said("registry: "));
    }
    // Before the first scene nobody is asked, and whoever switches the mod off for playing alone is asked no more from the next one on.
    Evening r("gauge-off");
    r.start();
    r.run(15);
    CHECK_EQ(r.fake.questions + r.fake.clocks, 0);
    r.player = 1;
    r.run(5);
    CHECK(r.fake.numbers > 0);
    r.mod->set_alone(false);
    r.player = 2;
    r.run(1);
    REQUIRE(app::asleep());
    r.fake.numbers = r.fake.clocks = 0;
    r.android.clear();
    r.run(25);
    CHECK(r.fake.numbers == 0 && r.fake.clocks == 0 && r.lines("headset: ").empty());
}

/// On a machine that has no such library, too: one line, and everything else goes on.
TEST(Gauge_ALibraryThatIsNotThere) {
    Evening r("gauge-throws");
    r.fake.throws = "knows";
    r.begins();
    r.run(35);
    CHECK_EQ(r.times("headset: ask: C++ exception: there is no OVRPlugin"), 1);
    CHECK_EQ(r.fake.questions, 1);
    const std::vector<std::string> lines = r.lines("headset: sandbox, alone, enemies 4; CPU 1920 MHz (most 1920); frames ");
    CHECK_EQ(lines.size(), size_t(3));
    CHECK_EQ(r.lines("headset: ").size(), size_t(4));
    CHECK(app::works<Items>() && !r.said("switched off"));
}

TEST(Gauge_NobodyKnowsWhereHeIs) {
    Evening r("gauge-nowhere");
    r.place = nullptr, r.enemies = -1;
    r.begins();
    r.run(11);
    CHECK_EQ(r.lines("headset: alone; CPU 1920 MHz").size(), size_t(1));
}

/// A crash in there is the last one, also after an hour in which it went well: without the line nobody misses anything. Another build of the mod asks again.
TEST(Gauge_ACrash) {
    for (const char* mode : {"whole-headset", "whole-headset-late"}) {
        Evening r(std::string("gauge-") + mode);
        CHECK(run_child(mode, r.folder.path).badly);
        for (int start = 0; start < 3; start++) {
            r.begins();
            CHECK_EQ(r.said("at work: headset: ask"), start == 0);
            CHECK(r.said("headset: the game has crashed while it was asked how busy it is, and this version of the mod does not ask it again"));
            r.player = 1;
            r.run(25);
            CHECK_MSG(r.fake.questions == 0 && r.fake.numbers == 0 && r.fake.clocks == 0 && r.lines("headset: sandbox").empty(), "%s, start %d: %d questions", mode, start, r.fake.numbers);
            CHECK(app::works<Items>() && !r.said("told: "));
        }
        r.start("build 2");
        r.player = 1;
        r.run(12);
        CHECK_EQ(r.lines("headset: sandbox, alone").size(), size_t(1));
    }
}
