// Somebody one can talk to stands on every machine and speaks there with its own player. That he cries out the host tells, who does not know with whom he speaks elsewhere.
#include "game/applying.hpp"
#include "script_port.hpp"

using namespace coop;
using namespace coop::sound;

namespace {

constexpr Object kHisMouth = 1, kGuardsMouth = 2;
constexpr rep::EntityId kHim = 31, kGuard = 32;

struct Street : Desk {
    explicit Street(rep::PeerId me) : Desk(me) {
        port.objects = {{kHisMouth, thing(Source::Is::Enemy, kHim, me == 0, 3)}, {kGuardsMouth, thing(Source::Is::Enemy, kGuard, me == 0, 3)}};
        port.objects[kHisMouth].person = true;
        port.owners = {{kHim, rep::kHost}, {kGuard, rep::kHost}};
        port.shown = {{kHim, {3, 1, 0}}, {kGuard, {4, 1, 0}}};
    }
    static Sound cry(rep::EntityId from, const char* line, bool urgent = false) {
        Sound s = sound(kVoice, {3, 1, 0});
        s.from = from, s.part = 3, s.line = line, s.urgent = urgent;
        return s;
    }
    std::vector<std::string> said() const {
        std::vector<std::string> all;
        for (const Voice v : port.sounding()) all.push_back(port.voices.at(v).sound.line);
        return all;
    }
};

}  // namespace

TEST(Voices_WhoeverSpeaksWithMeBearsItInSilence) {
    Street s(1);
    s.port.people[kHim] = Person::Speaks;
    s.tells(0, Desk::goes(1, Street::cry(kHim, "ow")), s.port.time - 0.2);
    s.tells(0, {Street::cry(kHim, "ow, short")}, s.port.time - 0.2);
    s.tells(0, Desk::goes(2, Street::cry(kGuard, "a guard")), s.port.time - 0.2);
    s.run(0.2);
    CHECK_MSG(s.said() == std::vector<std::string>{"a guard"}, "%zu voices", s.said().size());
    CHECK(s.port.hushed.empty());
    // Afterwards he does not say it either.
    s.port.people.clear();
    s.run(6);
    CHECK_EQ(s.said().size(), size_t(1));
    // Now he says nothing, and is heard.
    s.tells(0, Desk::goes(3, Street::cry(kHim, "once more")), s.port.time - 0.2);
    s.run(0.2);
    CHECK_EQ(s.said().size(), size_t(2));
}

TEST(Voices_AnUrgentCryEndsWhatHeSays) {
    Street s(1);
    s.port.people[kHim] = Person::Speaks;
    s.tells(0, Desk::goes(1, Street::cry(kHim, "my back", true)), s.port.time - 0.2);
    s.run(0.2);
    CHECK(s.said() == std::vector<std::string>{"my back"});
    CHECK(s.port.hushed == std::vector<rep::EntityId>{kHim});
}

TEST(Voices_WhatHeSaysToMeEndsHisCry) {
    Street s(1);
    s.tells(0, Desk::goes(1, Street::cry(kHim, "ow")), s.port.time - 0.2);
    s.run(0.2);
    REQUIRE(s.said().size() == 1);
    s.port.people[kHim] = Person::Speaks;
    s.frame();
    s.frame();
    CHECK_MSG(s.said().empty(), "he answers and cries at once");
    s.port.people.clear();
    s.run(6);
    CHECK(s.said().empty());
}

TEST(Voices_NothingIsHeardOfWhoIsNotHere) {
    Street s(1);
    s.port.people[kHim] = Person::Absent;
    Sound thud = Desk::sound(kStab, {3, 1, 0});
    thud.from = kHim;
    s.tells(0, Desk::goes(1, Street::cry(kHim, "ow", true)), s.port.time - 0.2);
    s.tells(0, {thud, Desk::sound(kGrip, {2, 0, 0})}, s.port.time - 0.2);
    s.run(0.2);
    REQUIRE(s.port.sounding().size() == 1);
    CHECK(s.port.voices.at(s.port.sounding()[0]).sound.event == made_up(kGrip));
    // Nor a club that knocks against him: his friend's hand is empty all at once, or stops in the air.
    Sound knock = Desk::sound(kClack, {3, 1, 0});
    knock.from = 77, knock.clash = true, knock.impact = {1, 2, 3, kHim};
    for (const Person he : {Person::Absent, Person::Nobody}) {
        s.run(2);
        s.port.people[kHim] = he;
        s.tells(0, {knock}, s.port.time - 0.2);
        s.run(0.2);
        CHECK_EQ(s.port.sounding().size(), he == Person::Absent ? size_t(1) : size_t(2));
    }
}

/// The box of a merchant whom he has not found falls to the floor, a friend tears at it and scans it: he sees none of that. What is heard besides from in there he hears.
TEST(Store_NothingIsHeardOfWhatHeDoesNotSee) {
    constexpr rep::EntityId kBox = 41, kPaid = 42;
    const auto of = [](rep::EntityId from, Sound sound) {
        sound.from = from;
        return sound;
    };
    Sound thud = Desk::sound(kClack, {3, 0, 0});
    thud.clash = true, thud.impact.intensity = 1;
    const auto all = [&](rep::EntityId box, u8 store) {
        Desk s(1);
        s.port.owners = {{kBox, rep::kHost}, {kPaid, rep::kHost}};
        s.port.shown = {{kBox, {3, 1, 0}}, {kPaid, {3, 1, 0}}};
        s.port.unseen_goods = {kBox};
        s.port.shut = 2;
        const double at = s.port.time - 0.2;
        Sound scanner = Desk::sound(kScanner, {3, 1, 0});
        scanner.store = store;
        s.tells(0, {of(box, thud), of(box, Desk::sound(kGrip, {3, 1, 0})), scanner, Desk::sound(kButton, {3, 1, 0})}, at);
        s.tells(0, Desk::goes(box, of(box, Desk::sound(kTear, {3, 1, 0}))), at);
        s.run(0.3);
        std::set<int> heard;
        for (const auto& [voice, played] : s.port.voices)
            for (int i = 0; i < kMadeUpSounds; i++)
                if (made_up(i) == played.sound.event) heard.insert(i);
        return heard;
    };
    CHECK((all(kBox, 2) == std::set<int>{kButton}));
    CHECK((all(kPaid, 2) == std::set<int>{kButton, kClack, kGrip, kTear}));
    CHECK((all(kPaid, 3) == std::set<int>{kButton, kClack, kGrip, kTear, kScanner}));
}

/// Whoever works a scanner says of which store it is. Of a merchant whom only he has found, of what that one sells and of what knocks against them nobody else hears anything.
TEST(Store_WhatIsToldOfOne) {
    constexpr Object kScannerOfAll = 21, kHisOwn = 22, kKnife = 23, kFloor = 24;
    Desk s(1);
    Source scanner = thing(Source::Is::Machine, 0);
    scanner.store = 3;
    s.port.objects = {{kScannerOfAll, scanner}, {kHisOwn, thing(Source::Is::Own, 0)}, {kKnife, thing(Source::Is::Item, 51)}, {kFloor, thing(Source::Is::Level, 0)}};
    s.port.owners = {{51, rep::PeerId(1)}};
    CHECK(s.make(Desk::sound(kButton, {3, 1, 0}), kScannerOfAll) != 0);
    CHECK(s.make(Desk::sound(kStab, {3, 1, 0}), kHisOwn) != 0);
    CHECK(s.make(Desk::sound(kButton, {4, 1, 0}), kHisOwn) != 0);
    s.late();
    std::vector<Sound> told = s.port.sounds_sent();
    REQUIRE(told.size() == 1);
    CHECK(told[0].event == made_up(kButton) && told[0].from == rep::kNoEntity && told[0].store == 3);
    s.port.sent.clear();
    for (const Object ground : {kHisOwn, kFloor}) {
        s.now += 1;
        const Vec3 at{ground == kFloor ? 5.0f : 6.0f, 0, 0};
        CHECK(s.core.clashes(kKnife, ground, at));
        Sound knock = Desk::sound(kClack, at);
        knock.clash = true;
        CHECK(s.make(knock, 0) != 0);
        s.late();
        told = s.port.sounds_sent();
        CHECK_MSG(told.size() == (ground == kFloor ? size_t(1) : size_t(0)), "%zu told", told.size());
        s.port.sent.clear();
    }
}

/// The host's speaks with the host's player. For him he bears it, and the others hear it.
TEST(Voices_OnlyForTheOthers) {
    Street s(0);
    s.port.objects[kHisMouth].cry = true;
    Sound ow = Desk::sound(kVoice, {3, 1, 0});
    ow.line = "ow";
    {
        const game::Applying of_a_guest;  // his hit is what makes him cry
        s.core.for_others({kHisMouth, ow});
    }
    s.frame();
    const std::vector<Sound> told = s.port.sounds_sent();
    REQUIRE(told.size() == 1);
    CHECK(told[0].from == kHim && told[0].part == 3 && told[0].line == "ow" && !told[0].urgent);
    CHECK(s.port.voices.empty());
    // What he says by himself is not for them.
    s.port.objects[kHisMouth].cry = false;
    s.core.for_others({kHisMouth, ow});
    s.frame();
    CHECK_EQ(s.port.sounds_sent().size(), size_t(1));
}
