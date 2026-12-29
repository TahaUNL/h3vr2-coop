// Somebody's headset has a feature off: who reads what, and when.
#include <array>
#include <memory>
#include <set>

#include "base/letters.hpp"
#include "game/panel/toasts.hpp"
#include "game/schema.hpp"
#include "helpers.hpp"
#include "mod/missing.hpp"
#include "rep/memory_link.hpp"
#include "rep/replicator.hpp"

using namespace coop;
using namespace coop::mod;
using rep::PeerPhase;

namespace {

const char* const kNames[] = {"Hanna", "Ayse", "Ben", "Cem"};

/// Up to four headsets in one game, with the real registry between them: what one says arrives as late as in the network, or not at all, and who loads knows nothing of the others.
struct Room {
    struct Headset final : rep::Listener, Missing::Port {
        Room& room;
        rep::PeerId id;
        Lacks lacks;
        std::set<std::string> crashed;
        std::vector<std::string> read;
        double loads = 1;     // seconds, the next scene
        double there_at = 0;  // it stands then; 0: it does
        std::unique_ptr<rep::MemoryLink> link;
        std::unique_ptr<rep::Replicator> registry;  // none: he is in no game
        Missing missing{*this};
        Headset(Room& r, rep::PeerId n) : room(r), id(n) {}

        void enters() {
            link = id == rep::kHost ? room.net.host() : room.net.join(id);
            registry = rep::Replicator::create(*link, *this, {});
            missing.game_begins(room.now);
        }
        void leaves() {
            room.net.lose(id);
            registry.reset(), link.reset(), there_at = 0;
            missing.game_ends();
        }
        bool plays() const { return registry && registry->phase(id) == PeerPhase::InWorld; }
        void frame() {
            if (registry) registry->receive(room.now);
            missing.update(room.now);
            if (there_at > 0 && room.now >= there_at) there_at = 0, registry->world_ready(registry->world());
            if (registry) registry->flush(room.now);
        }
        void off(const char* feature, bool on_again = false) { lacks.off = on_again ? u16(lacks.off & ~missed_by_others(feature)) : u16(lacks.off | missed_by_others(feature)); }
        /// Since the last time.
        std::string all() {
            std::string out;
            for (const std::string& s : read) out += (out.empty() ? "" : "; ") + s;
            read.clear();
            return out;
        }

        // rep::Listener
        void world_opened() override { missing.world_opens(), there_at = room.now + loads; }
        void peer_left(rep::PeerId p) override { missing.gone(p); }
        void event(rep::Entity*, rep::EventKind kind, Bytes b, rep::PeerId from, double) override {
            CHECK_EQ(kind, rep::EventKind(coop::game::kMissing));
            missing.heard(from, b, room.now);
        }
        // Missing::Port
        Lacks mine() override { return lacks; }
        bool off_after_a_crash(const std::string& f) override { return crashed.count(f) > 0; }
        rep::PeerId self() override { return id; }
        PeerPhase phase(rep::PeerId p) override { return registry ? registry->phase(p) : PeerPhase::Absent; }
        letters::Name name(rep::PeerId p) override { return {kNames[p]}; }
        void send(rep::PeerId to, Bytes b) override { CHECK(registry->send_event(rep::kNoEntity, coop::game::kMissing, b, rep::Audience::one(to), rep::Delivery::Ordered)); }
        void tell(const Sentence& s) override { read.push_back(s.title + " | " + s.text); }
    };
    TestLog log;
    rep::MemoryNet net{1};
    std::vector<std::unique_ptr<Headset>> all;
    double now = 100;

    explicit Room(int headsets = 4) {
        for (rep::Way& w : net.way) w.latency = 0.04;
        for (int i = 0; i < headsets; i++) all.push_back(std::make_unique<Headset>(*this, rep::PeerId(i)));
    }
    Headset& operator[](int i) { return *all[size_t(i)]; }
    void run(double seconds) {
        for (const double end = now + seconds; now < end;) {
            net.now = now += 1.0 / 72;
            for (auto& h : all) h->frame();
        }
    }
    void next_level() { CHECK(all[0]->registry->open_world({}) != 0); }
    void hosts() {
        all[0]->enters();
        next_level();
        run(2);
        REQUIRE(all[0]->plays());
    }
    void joins(int i) {
        all[size_t(i)]->enters();
        run(3);
        REQUIRE(all[size_t(i)]->plays());
    }
    void leaves(int i) {
        all[size_t(i)]->leaves();
        run(1);
    }
    /// Another player with another headset.
    void is_somebody_else(int i) { all[size_t(i)] = std::make_unique<Headset>(*this, rep::PeerId(i)); }
    /// What everybody has read since the last time, in one line.
    std::string everybody() {
        std::string out;
        for (auto& h : all) out += (h->id == 0 ? "" : " / ") + h->all();
        return out;
    }
};

const std::string kMine = "Co-op: items off | Not shared with the others: guns. Turn on here: Options.";
std::string of(const char* name) { return std::string("Co-op: items off | Not shared with ") + name + ": guns. Turn on there: Options."; }

}  // namespace

TEST(Missing_EverybodyReadsItWhenSomebodyComes) {
    for (const int whose : {0, 1}) {
        Room r;
        r[whose].off("items");
        r.hosts();
        // The host can turn it on before anybody is there.
        CHECK_EQ(r[0].all(), whose == 0 ? kMine : std::string());
        r.joins(1);
        for (const int i : {0, 1}) CHECK_EQ(r[i].all(), i == whose ? kMine : of(kNames[whose]));
        for (int level = 0; level < 3; level++) r.next_level(), r.run(60);
        for (const int i : {0, 1}) CHECK_EQ(r[i].all(), std::string());  // not more often
        r.joins(2);
        for (const int i : {0, 1, 2}) CHECK_EQ(r[i].all(), i == whose ? kMine : of(kNames[whose]));
        r.leaves(2);
        r.joins(2);
        for (const int i : {0, 1, 2}) CHECK_EQ(r[i].all(), i == whose ? kMine : of(kNames[whose]));
        // The next evening without it being off: nobody reads anything.
        r[whose].off("items", true);
        r.joins(3);
        for (const int i : {0, 1, 2, 3}) CHECK_EQ(r[i].all(), std::string());
    }
}

TEST(Missing_TurnedOffAndOnInTheMiddle) {
    Room r(3);
    r.hosts(), r.joins(1), r.joins(2);
    r[1].off("items");
    r.run(1);
    CHECK_EQ(r[0].all() + r[2].all(), of("Ayse") + of("Ayse"));
    CHECK_EQ(r[1].all(), std::string());  // he has been told why at once, by the one who switched it off
    r[1].off("sound");
    r.run(1);
    CHECK_EQ(r[0].all(), std::string("Co-op: sound off | Not shared with Ayse: sounds. Turn on there: Options."));  // the guns he knows of
    r[1].off("items", true), r[1].off("sound", true);
    r.run(1);
    CHECK_EQ(r[1].all(), std::string());
    CHECK_EQ(r[0].all(), std::string());
    r[1].off("items");
    r.run(1);
    CHECK_EQ(r[0].all(), of("Ayse"));
}

/// The next level is made on every headset in its own time, and the host is there first as a rule. It is also when most of it is done for the first time: something fails.
TEST(Missing_WhatGoesOffAroundTheNextLevel) {
    for (const int whose : {0, 1})
        for (const std::array<double, 3> loads : {std::array{1.0, 2.0, 3.0}, {3.0, 2.0, 1.0}, {1.0, 3.0, 2.0}})
            for (const double when : {-0.1, -0.05, -0.03, -0.01, 0.01, 0.03, 0.05, 0.1, 0.5, 1.5, 2.5, 4.0}) {
                Room r(3);
                r.hosts(), r.joins(1), r.joins(2);
                for (int i = 0; i < 3; i++) r[i].loads = loads[size_t(i)];
                // `when`: seconds after the host has begun it. In the first moments his guests have not heard of it, and what they say then is lost.
                const auto around = [&](bool on_again) {
                    r.run(0.2 + std::min(when, 0.0));
                    if (when < 0) r[whose].off("items", on_again), r.run(-when);
                    r.next_level();
                    r.run(std::max(when, 0.0));
                    if (when >= 0) r[whose].off("items", on_again);
                    r.run(6);
                };
                std::string expected;
                for (int i = 0; i < 3; i++) expected += std::string(i ? " / " : "") + (i == whose ? std::string() : of(kNames[whose]));
                around(false);
                CHECK_MSG(r.everybody() == expected, "player %d, after %.2f s, they load %.0f, %.0f and %.0f s", whose, when, loads[0], loads[1], loads[2]);
                // And that it is on again is known as well: so it is news when it goes off once more.
                around(true);
                CHECK_EQ(r.everybody(), std::string(" /  / "));
                r[whose].off("items");
                r.run(1);
                CHECK_MSG(r.everybody() == expected, "on again: player %d, after %.2f s, they load %.0f, %.0f and %.0f s", whose, when, loads[0], loads[1], loads[2]);
            }
}

/// While I load somebody goes, and another player gets his number. I have never seen that it was free.
TEST(Missing_SomebodyElseGetsTheNumber) {
    for (const int whose : {0, 2})
        for (const double loads : {0.5, 8.0}) {  // the new one is there before me or after me
            Room r(3);
            r[whose].off("items");
            r.hosts(), r.joins(1), r.joins(2);
            r.run(5);
            r.everybody();
            r[whose].loads = 5;
            r.next_level();
            r.run(1);
            r.leaves(1);
            r.is_somebody_else(1);
            r[1].loads = loads;
            r[1].enters();
            r.run(12);
            for (int i = 0; i < 3; i++) CHECK_EQ(r[i].all(), i == whose ? kMine : of(kNames[whose]));
        }
    // What the one before him had off is not his.
    Room r(2);
    r[1].off("items");
    r.hosts(), r.joins(1);
    CHECK_EQ(r[0].all(), of("Ayse"));
    r[0].loads = 5;
    r.next_level();
    r.run(1);
    r.leaves(1);
    r[0].missing.stood_still(r.now, r.now);
    r.run(5);
    CHECK_EQ(r[0].all(), std::string());
    r.is_somebody_else(1);
    r.joins(1);
    CHECK_EQ(r.everybody(), std::string(" / "));
}

TEST(Missing_TwoHeadsets) {
    Room r(2);
    r[0].off("items"), r[1].off("bodies"), r[1].off("puppets");
    r[1].lacks.for_good = r[1].lacks.off;
    r.hosts();
    r[0].all();
    r.joins(1);
    CHECK_EQ(r[0].all(), kMine + "; Co-op: 2 parts off | Not shared with Ayse: bodies. It cannot run there.");
    CHECK_EQ(r[1].all(), "Co-op: 2 parts off | Not shared with the others: bodies. It cannot run here.; " + of("Hanna"));
}

/// The evening of the 25th of December: it was told thirteen seconds after the start, and the headset lay on its charger until the next evening.
TEST(Missing_WhatNobodyCouldRead) {
    Room r(2);
    r[0].crashed = {"items", "mirror"};
    r[0].off("items");
    const std::string crash = "Co-op: items off | The game has crashed in it. Turn on: co-op panel, Options.; Co-op: mirror off | The game has crashed in it. Turn on: co-op panel, Options.";
    r[0].missing.first_scene({"items", "mirror"}, r.now);
    CHECK_EQ(r[0].all(), crash);
    r.run(20);
    const double since = r.now;
    r.now += 70'000;
    r[0].missing.stood_still(since, r.now);
    r.run(1);
    CHECK_EQ(r[0].all(), std::string());  // he is just putting it on
    r.run(4);
    CHECK_EQ(r[0].all(), crash);
    // He has worn it for a while now, and has read it.
    r.run(100);
    r[0].missing.stood_still(r.now, r.now + 500);
    r.now += 500;
    r.run(10);
    CHECK_EQ(r[0].all(), std::string());

    // In a game: what the other one lacks is said again, too. And not what he has turned on meanwhile.
    r[1].off("sound");
    r.hosts(), r.joins(1);
    CHECK_EQ(r[0].read.size(), size_t(3));
    r[0].all();
    r[0].missing.stood_still(r.now, r.now + 30);
    r.now += 30;
    r[0].off("items", true);
    r.run(5);
    CHECK_EQ(r[0].all(), std::string("Co-op: sound off | Not shared with Ayse: sounds. Turn on there: Options."));
}

/// He lifts it to look at the clock, lays it down again, and puts it on in the evening.
TEST(Missing_LiftedForAMoment) {
    Room r(1);
    r[0].off("items");
    r.hosts();
    CHECK_EQ(r[0].all(), kMine);
    for (const double seconds : {600.0, 6000.0}) {
        r[0].missing.stood_still(r.now, r.now + seconds), r.now += seconds;
        r.run(1.5);
        CHECK_EQ(r[0].all(), std::string());
    }
    r.run(5);
    CHECK_EQ(r[0].all(), kMine);
    r.run(60);
    CHECK_EQ(r[0].all(), std::string());
}

/// What has happened while it lay there arrives in the first frames, before he can read.
TEST(Missing_HeardWhileHePutsItOn) {
    Room r(2);
    r.hosts(), r.joins(1);
    r[1].missing.stood_still(r.now - 30, r.now);
    r[0].off("items");
    r.run(1);
    CHECK_EQ(r[1].all(), of("Hanna"));
    r.run(5);
    CHECK_EQ(r[1].all(), of("Hanna"));
    r.run(60);
    CHECK_EQ(r[1].all(), std::string());
}

TEST(Missing_TheSentencesFit) {
    const TestLog log;
    const std::string names[] = {"", "Ada", "Captain Meatball IV", std::string(32, 'W'), "Дмитрий Александрович", "Ayşe Gül Çağlayangil", "Wojciech Żółkiewski", "Юмжагийн Щукина", "王小明王小明王小明", "صصصصصصصصصصصصصص", "김민준김민준김민준", "👨\u200D👩👨\u200D👩👨\u200D👩👨\u200D👩"};
    const char* const features[] = {"scene", "run", "world", "puppets", "bodies", "local player", "enemies", "items", "combat", "ranges", "sound", "map", "stores"};
    const auto fits = [](const Sentence& s) {
        CHECK_MSG(panel::width(s.text, 1) <= panel::Toasts::kTextRoom, "too long for a message: %s", s.text.c_str());
        CHECK_MSG(panel::width(s.title, 1) <= 14, "%s", s.title.c_str());
        CHECK_MSG(s.text.find("Options.") != std::string::npos || s.text.find("cannot run") != std::string::npos, "it says nothing about what to do: %s", s.text.c_str());
    };
    u16 all = 0;
    for (const char* f : features) {
        CHECK_MSG(missed_by_others(f) != 0 && !(all & missed_by_others(f)), "%s", f);
        all |= missed_by_others(f);
        fits(has_crashed(f));
    }
    for (const char* f : {"mirror", "panel", "content", "network", "mod", "no such thing"}) CHECK_EQ(int(missed_by_others(f)), 0);
    for (const std::string& name : names)
        for (int off = 1; off <= all; off++)
            for (const u16 for_good : {u16(0), u16(off)}) fits(not_shared({u16(off), for_good}, name));
    CHECK_EQ(not_shared({all, 0}, "Ada").text, std::string("Not shared with Ada: guns and more. Turn on there: Options."));
    // Cut between two letters of any script, and none of them turns the sentence round.
    CHECK_EQ(not_shared({all, 0}, "Дмитрий Александрович").text, std::string("Not shared with Дмитрий Алек…: guns and more. Turn on there: Options."));
    CHECK_EQ(not_shared({all, 0}, "田中直樹", letters::Shapes::Japan).text, "Not shared with " + letters::alone("田中直樹", letters::Shapes::Japan) + ": guns and more. Turn on there: Options.");
    CHECK_EQ(not_shared({all, 0}, "محمد").text, "Not shared with " + letters::alone("محمد") + ": guns and more. Turn on there: Options.");
    CHECK_EQ(not_shared({u16(missed_by_others("items") | missed_by_others("world")), 0}, "Ada").text, std::string("Not shared with Ada: guns and doors. Turn on there: Options."));
    CHECK_EQ(not_shared({missed_by_others("stores"), 0}, "").text, std::string("Not shared with the others: shops. Turn on here: Options."));
}

TEST(Missing_NonsenseIsNotRead) {
    Room r(2);
    r.hosts(), r.joins(1);
    for (const std::vector<u8>& bytes : {std::vector<u8>{}, {1}, {0, 0, 0, 0}, {1, 0, 0, 0, 1, 7}, std::vector<u8>(50, 0xFF)}) r[0].missing.heard(1, bytes, r.now);
    r[0].missing.heard(200, std::vector<u8>{1, 0, 0, 0, 1}, r.now);
    CHECK_EQ(r[0].all(), std::string());
}
