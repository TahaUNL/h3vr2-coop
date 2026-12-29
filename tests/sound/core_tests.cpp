// Short sounds, path by path: what is told, and when and from where the others hear it.
#include <cmath>

#include "game/applying.hpp"
#include "script_port.hpp"

using namespace coop;
using namespace coop::sound;

namespace {

using Is = Source::Is;

constexpr Object kHand = 1, kMyGun = 2, kHisGun = 3, kDoor = 4, kSplinter = 5, kWall = 6, kFoe = 7;
constexpr rep::EntityId kMyBody = 11, kGunId = 12, kHisGunId = 13, kFoeId = 14;

/// The host with a gun of his own, a gun of player 2 that lies there, a door, an enemy.
struct Room : Desk {
    explicit Room(rep::PeerId me = 0) : Desk(me) {
        port.objects = {{kHand, thing(Is::Me, kMyBody, true, 16)}, {kMyGun, thing(Is::Item, kGunId)},   {kHisGun, thing(Is::Item, kHisGunId, false)},
                        {kDoor, thing(Is::Level, 0)},              {kSplinter, thing(Is::Unknown, 0)}, {kWall, thing(Is::Level, 0)},
                        {kFoe, thing(Is::Enemy, kFoeId, me == 0, 3)}};
        port.owners = {{kMyBody, me}, {kGunId, me}, {kHisGunId, rep::PeerId(2)}, {kFoeId, rep::PeerId(0)}};
        port.shown = {{kMyBody, {0, 1, 0}}, {kGunId, {1, 1, 0}}, {kHisGunId, {2, 0, 0}}, {kFoeId, {3, 1, 0}}};
    }
    /// What goes out at the end of this frame. The next one is far enough away for the same sound to count again.
    std::vector<Sound> told() {
        late();
        now += 0.05;
        const auto all = port.sounds_sent();
        port.sent.clear();
        return all;
    }
};

Sound clash(int event, Vec3 at) {
    Sound s = Desk::sound(event, at);
    s.clash = s.muffled = true;
    s.impact = {0.5f, 2, 3, rep::kNoEntity};
    return s;
}

}  // namespace

TEST(Core_WhatMyHandDoesIsToldWithEverythingThatBelongsToIt) {
    Room r;
    Sound s = Desk::sound(kGrip, {0.2f, 1.1f, 0.3f});
    s.dials.set(Dial::Intensity, 0.7f);
    s.muffled = true;
    CHECK(r.make(s, kHand) != 0);
    const auto told = r.told();
    REQUIRE(told.size() == 1);
    CHECK(told[0].event == made_up(kGrip));
    CHECK_EQ(told[0].from, kMyBody);
    CHECK_EQ(told[0].part, 16);
    CHECK(distance(told[0].at, s.at) < 0.01f);
    CHECK(told[0].dials == s.dials);
    CHECK(told[0].muffled && !told[0].clash);
    CHECK(r.told().empty());
    CHECK_EQ(r.core.counts().told, 1u);
}

TEST(Core_AllSoundsOfAFrameGoTogether) {
    Room r;
    r.make(kGrip, kHand);
    r.make(kBolt, kMyGun);
    r.make(kStab, kFoe);
    r.late();
    CHECK_EQ(r.port.sent.size(), size_t(1));
    CHECK(r.port.sent[0].to.to == rep::Audience::To::Others);
    CHECK_EQ(r.port.sounds_sent().size(), size_t(3));
}

TEST(Core_OutsideOfTheWorldTheGameGoesOnAlone) {
    Room r;
    r.port.here[0] = false;
    CHECK(r.make(kBolt, kHisGun) != 0);
    CHECK(r.make(kGrip, kHand) != 0);
    CHECK(r.core.clashes(kHisGun, kWall, {}));
    r.port.looked = 0;
    r.late();
    CHECK(r.port.sent.empty());
    // Nothing is kept for later either.
    r.port.here[0] = true;
    CHECK(r.told().empty());
}

TEST(Core_NobodyLooksWhereASoundComesFromThatCannotMatter) {
    Room r;
    r.port.looked = 0;
    for (int e : {kLever, kGunshot, kRicochet, kBoom, kStepping, kMenu, kSong}) CHECK(r.make(e, kDoor) != 0);
    CHECK_EQ(r.port.looked, 0);
    CHECK(r.told().empty());
}

TEST(Core_SomebodyElsesThingIsSilentHere) {
    Room r;
    CHECK_EQ(r.make(kBolt, kHisGun), Voice(0));
    CHECK(r.told().empty());
    CHECK_EQ(r.core.counts().swallowed, 1u);
}

TEST(Core_APlaceWithoutAnObjectBelongsToWhatIsNear) {
    Room r;
    const Vec3 at{4, 1, 4};
    r.port.nearby = {true, true, 5};  // a friend's thing lies beside it
    CHECK(r.make(kBolt, 0, at) != 0);
    auto told = r.told();
    REQUIRE(told.size() == 1);
    CHECK_EQ(told[0].from, rep::kNoEntity);
    CHECK(distance(told[0].at, at) < 0.01f);

    r.port.nearby = {false, true, 0.7f};  // a grenade of somebody else: his machine tells it
    CHECK_EQ(r.make(kBolt, 0, at), Voice(0));
    r.port.nearby = {false, true, 0.5f};
    CHECK(r.make(kBolt, 0, at) != 0);
    CHECK_EQ(r.told().size(), size_t(1));
    r.port.nearby = {false, false, 0.7f};
    CHECK(r.make(kBolt, 0, at) != 0);
    CHECK(r.told().empty());
    // The same when the object is one that nobody knows: the pieces of a box.
    r.port.nearby = {false, false, 0.3f};
    CHECK(r.make(kBolt, kSplinter, at) != 0);
    CHECK_EQ(r.told().size(), size_t(1));
}

TEST(Core_ASoundThatIsNotInTheTable) {
    Room r;
    CHECK(r.make(kStrange, kMyGun) != 0);
    CHECK_EQ(r.make(kStrange, kHisGun), Voice(0));
    CHECK(r.make(kStrange, kDoor) != 0);
    const auto told = r.told();
    REQUIRE(told.size() == 1);
    CHECK(told[0].event == made_up(kStrange));
}

TEST(Core_NonsenseIsPlayedAndNotTold) {
    Room r;
    CHECK(r.make(Desk::sound(kGrip, {std::nanf(""), 0, 0}), kHand) != 0);
    CHECK(r.core.asks({kHand, Sound{}}).play);
    CHECK(r.told().empty());
}

TEST(Core_InsideAnApplyingOnlyWhatEverybodyMakesIsHeard) {
    Room r;
    {
        const game::Applying others;
        CHECK_EQ(r.make(kBolt, kMyGun), Voice(0));
        CHECK_EQ(r.make(kButton, kDoor), Voice(0));
        CHECK(r.make(kLever, kDoor) != 0);
        CHECK(r.make(kBoom, kSplinter) != 0);
        CHECK(r.make(kStepping, kFoe) != 0);
        CHECK(r.make(kReload, kFoe) != 0);  // the host's enemy: his answer to a hit of a guest is heard from here
    }
    auto told = r.told();
    REQUIRE(told.size() == 1);
    CHECK(told[0].event == made_up(kReload));
    {
        const game::Applying late(game::Applying::Credit::LocalPlayer);  // my own deed, shown late
        CHECK(r.make(kBolt, kMyGun) != 0);
    }
    CHECK_EQ(r.told().size(), size_t(1));
    {
        const Quiet quiet;
        CHECK(r.make(kBolt, kHisGun) != 0);
        CHECK(r.make(kGrip, kHand) != 0);
        CHECK(r.make(kReload, kFoe) != 0);
        CHECK(r.core.clashes(kMyGun, kWall, {1, 2, 3}));
        CHECK(r.make(clash(kClack, {1, 2, 3})) != 0);
    }
    CHECK(r.told().empty());
}

// ---- collisions

TEST(Core_ACollisionIsRecognisedByItsPlace) {
    Room r;
    const Vec3 at{1.25f, 0, -3.5f};
    CHECK(r.core.clashes(kMyGun, kWall, at));
    CHECK(r.core.clashes(kSplinter, kWall, {7, 0, 0}));
    CHECK(r.make(clash(kClack, at)) != 0);
    CHECK(r.make(clash(kClack, {7, 0, 0})) != 0);               // every machine has its own splinters
    CHECK(r.make(clash(kClack, {1.2500001f, 0, -3.5f})) != 0);  // not the one that was announced
    const auto told = r.told();
    REQUIRE(told.size() == 1);
    CHECK_EQ(told[0].from, kGunId);
    CHECK(told[0].clash);
    CHECK_EQ(told[0].impact.strength, u8(2));
    CHECK_EQ(told[0].impact.surface, i8(3));
    CHECK_EQ(told[0].impact.with, rep::kNoEntity);
    // Announced and never played: the ground makes no sound. It is forgotten with the frame.
    CHECK(r.core.clashes(kMyGun, kWall, at));
    r.late();
    CHECK(r.make(clash(kClack, at)) != 0);
    CHECK(r.told().empty());
}

TEST(Core_ACollisionOfSomebodyElsesThingIsNotPlayedHere) {
    Room r;
    CHECK(!r.core.clashes(kHisGun, kWall, {}));
    CHECK(!r.core.clashes(kHisGun, kMyGun, {}));
}

TEST(Core_WhenMyThingMeetsHisOneOfUsIsHeard) {
    // First here, and his news comes later: he had it on his machine too.
    Room r;
    const Vec3 at{2, 0, 0};
    CHECK(r.core.clashes(kMyGun, kHisGun, at));
    CHECK(r.make(clash(kClack, at)) != 0);
    const auto told = r.told();
    REQUIRE(told.size() == 1);
    CHECK_EQ(told[0].impact.with, kHisGunId);
    Sound his = clash(kClonk, {2.1f, 0, 0});
    his.from = kHisGunId;
    his.impact.with = kGunId;
    r.tells(2, {his}, r.port.time + 0.1);
    r.run(0.5);
    CHECK_EQ(r.core.counts().heard, 0u);
    CHECK_EQ(r.core.counts().twice, 1u);

    // The other way round: his is heard, and then they meet here.
    r.run(1);
    r.tells(2, {his}, r.port.time - 0.09);
    r.run(0.1);
    CHECK_EQ(r.core.counts().heard, 1u);
    CHECK(!r.core.clashes(kMyGun, kHisGun, at));
    r.run(1);
    CHECK(r.core.clashes(kMyGun, kHisGun, at));  // they meet again
}

// ---- heard here

TEST(Core_IsHeardWhenItsMakerIsSeenDoingIt) {
    Room r;
    r.port.behind[2] = 0.15;
    Sound s = Desk::sound(kBolt);
    s.from = kHisGunId;
    const double made = r.port.time;
    r.tells(2, {s}, made);
    double heard = 0;
    for (int i = 0; i < 40 && heard == 0; i++) {
        r.frame();
        if (!r.port.sounding().empty()) heard = r.port.time;
    }
    CHECK_IN_RANGE(heard - made, 0.15, 0.15 + kFrame + 1e-6);

    // Of somebody of whom nothing has been shown yet: at once.
    r.port.behind.erase(3);
    r.tells(3, {Desk::sound(kGrip, {1, 1, 1})}, r.port.time);
    r.frame();
    CHECK_EQ(r.port.sounding().size(), size_t(2));
}

TEST(Core_InTheOrderInWhichTheyWereMade) {
    Room r;
    r.tells(2, {Desk::sound(kBolt, {1, 0, 0})}, r.port.time + 0.05);
    r.tells(2, {Desk::sound(kGrip, {2, 0, 0}), Desk::sound(kStab, {3, 0, 0})}, r.port.time);
    r.run(0.4);
    const auto v = r.port.sounding();
    REQUIRE(v.size() == 3);
    CHECK(r.port.voice(v[0]).sound.event == made_up(kGrip));
    CHECK(r.port.voice(v[1]).sound.event == made_up(kStab));
    CHECK(r.port.voice(v[2]).sound.event == made_up(kBolt));
}

TEST(Core_WhatComesTooLateIsLeftOut) {
    Room r;
    r.tells(2, {Desk::sound(kBolt)}, r.port.time - 0.5);
    r.tells(2, {Desk::sound(kGrip)}, r.port.time - 0.3);  // 0.2 too late: still belongs to what is seen
    r.run(0.1);
    CHECK_EQ(r.core.counts().late, 1u);
    CHECK_EQ(r.core.counts().heard, 1u);
}

TEST(Core_ItComesFromTheThingAsLongAsThatIsShown) {
    Room r;
    Sound s = Desk::sound(kBolt, {2.4f, 0.2f, 0});  // where it was for its owner
    s.from = kHisGunId;
    r.tells(2, {s}, r.port.time - 0.1);
    r.frame();
    const auto v = r.port.sounding();
    REQUIRE(v.size() == 1);
    CHECK(r.port.voice(v[0]).speaker >= 0);
    CHECK(r.port.voice(v[0]).at == r.port.shown[kHisGunId]);
    r.port.shown[kHisGunId] = {2.5f, 1, 0};
    r.frame();
    CHECK((r.port.voice(v[0]).at == Vec3{2.5f, 1, 0}));
    // Thrown into a bag: it rings out where it was.
    r.port.shown.erase(kHisGunId);
    r.port.owners.erase(kHisGunId);
    r.frame();
    CHECK((r.port.voice(v[0]).at == Vec3{2.5f, 1, 0}));
    CHECK(!r.port.voice(v[0]).stopped);
}

TEST(Core_ItLooksTheWayThatTheThingLooks) {
    // What is said, cut or struck away from me is softer: so it matters how his body and his blade are turned.
    Room r;
    const auto turned = [](float degrees) { return axis_angle({0, 1, 0}, degrees * kPi / 180); };
    const auto looks = [&](Voice v) { return r.port.voice(v).looks * Vec3{0, 0, 1}; };
    r.port.turned_by[kHisGunId] = turned(90);
    Sound s = Desk::sound(kBolt, r.port.shown[kHisGunId]);
    s.from = kHisGunId;
    r.tells(2, {s}, r.port.time - 0.1);
    r.frame();
    const auto v = r.port.sounding();
    REQUIRE(v.size() == 1);
    CHECK(distance(looks(v[0]), {1, 0, 0}) < 1e-4f);
    r.port.turned_by[kHisGunId] = turned(180);  // he turns round
    r.frame();
    CHECK(distance(looks(v[0]), {0, 0, -1}) < 1e-4f);
    // It is not where he has it: from the place alone, as the game does it.
    s.at = {9, 1, 0};
    r.tells(2, {s}, r.port.time - 0.1);
    r.frame();
    REQUIRE(r.port.sounding().size() == 2);
    CHECK(distance(looks(r.port.sounding()[1]), {0, 0, 1}) < 1e-4f);
}

TEST(Core_AThingThatIsStillOnItsWayIsHeardWhereItsOwnerHasIt) {
    // He has just pulled it out of the shelf; here it still lies there, or its picture is not ready.
    Room r;
    Sound s = Desk::sound(kBolt, {9, 1, 0});
    s.from = kHisGunId;
    r.tells(2, {s}, r.port.time - 0.1);
    r.frame();
    const auto v = r.port.sounding();
    REQUIRE(v.size() == 1);
    CHECK(distance(r.port.voice(v[0]).at, {9, 1, 0}) < 0.01f);
    CHECK_EQ(r.port.voice(v[0]).speaker, -1);
    r.run(0.1);
    CHECK(distance(r.port.voice(v[0]).at, {9, 1, 0}) < 0.01f);
}

TEST(Core_TheThingIsGoneBeforeItIsHeard) {
    // A box is torn open, a capsule crushed, a grenade bursts: the last sound of a thing comes when it is not there any more.
    Room r;
    Sound s = Desk::sound(kTear, {4, 1, 2});
    s.event = made_up(kBolt);
    s.from = 99;
    r.tells(2, {s}, r.port.time - 0.1);
    r.frame();
    const auto v = r.port.sounding();
    REQUIRE(v.size() == 1);
    CHECK(distance(r.port.voice(v[0]).at, {4, 1, 2}) < 0.01f);
}

TEST(Core_WhoIsTooFarAwayHearsNothing) {
    Room r;
    const auto hears = [&](int event, float metres, bool collision) {
        r.run(1);
        const u32 before = r.core.counts().heard;
        r.tells(2, {collision ? clash(event, {metres, 0, 0}) : Desk::sound(event, {metres, 0, 0})}, r.port.time - 0.1);
        r.frame();
        return r.core.counts().heard != before;
    };
    CHECK(hears(kBolt, 59, false));
    CHECK(!hears(kBolt, 61, false));
    CHECK(hears(kClack, 24, true));
    CHECK(!hears(kClack, 26, true));
    CHECK_EQ(r.core.counts().far, 2u);
    r.port.heads.clear();  // between two scenes
    CHECK(!hears(kBolt, 1, false));
}

TEST(Core_WhatWasUnknownIsAskedAgainInTheNextWorld) {
    // The game loads its sounds when it starts. Whoever asks too early must not go without one for the whole evening.
    Room r;
    r.port.unknown = {kGrip};
    r.tells(2, {Desk::sound(kGrip)}, r.port.time - 0.1);
    r.run(0.3);
    CHECK(r.port.sounding().empty());
    r.port.unknown.clear();
    r.tells(2, {Desk::sound(kGrip)}, r.port.time - 0.1);
    r.run(0.3);
    CHECK_EQ(r.core.counts().unknown, 2u);  // in this world it is not asked again
    r.core.world_opened();
    r.tells(2, {Desk::sound(kGrip)}, r.port.time - 0.1);
    r.run(0.3);
    CHECK_EQ(r.core.counts().unknown, 2u);
    CHECK_EQ(r.core.counts().heard, 1u);
}

TEST(Core_AnUnknownSoundIsAskedAboutOnce) {
    Room r;
    r.port.unknown = {kStrange, kGrip};
    for (int i = 0; i < 5; i++) {
        r.tells(2, {Desk::sound(kStrange), Desk::sound(kGrip), Desk::sound(kBolt)}, r.port.time - 0.1);
        r.run(1);
    }
    CHECK_EQ(r.core.counts().unknown, 10u);
    CHECK_EQ(r.core.counts().heard, 5u);
    CHECK_EQ(r.port.asked_known, 3);
    // Not even known to the table of this machine.
    std::vector<u8> b;
    encode(Table{}, std::span<const Sound>{}, b);
    r.core.event(game::kSound, b, 2, r.port.time);
    r.run(0.2);
    CHECK_EQ(r.core.counts().unreadable, 0u);
    const u8 rubbish[] = {9, 1, 2};
    r.core.event(game::kSound, rubbish, 2, r.port.time);
    r.core.event(game::kLongSound, rubbish, 2, r.port.time);
    CHECK_EQ(r.core.counts().unreadable, 2u);
}

TEST(Core_AFailedQuestionIsAskedAgain) {
    for (int event : {kBolt, kStrange}) {
        Room r;
        r.port.throws = 2;
        for (int i = 0; i < 4; i++) {
            r.tells(2, {Desk::sound(event)}, r.port.time - 0.1);
            r.run(0.5);
        }
        CHECK_EQ(r.failures, 2);
        CHECK_EQ(r.core.counts().heard, 2u);
        CHECK_EQ(r.port.asked_known, 3);
        // If it never answers it is left alone.
        Room dumb;
        dumb.port.throws = 1000;
        for (int i = 0; i < 20; i++) {
            dumb.tells(2, {Desk::sound(event)}, dumb.port.time - 0.1);
            dumb.run(0.5);
        }
        CHECK_EQ(dumb.failures, 4);
    }
}

TEST(Core_AFailureOfTheGameCostsOneSound) {
    Room r;
    r.port.known(made_up(kBolt));
    r.tells(2, {Desk::sound(kBolt, {1, 0, 0}), Desk::sound(kBolt, {2, 0, 0}), Desk::sound(kBolt, {3, 0, 0})}, r.port.time - 0.1);
    r.frame();
    r.run(1);
    for (auto& [v, p] : r.port.voices) p.over = true;
    r.tells(2, {Desk::sound(kBolt, {1, 0, 0}), Desk::sound(kBolt, {2, 0, 0}), Desk::sound(kBolt, {3, 0, 0})}, r.port.time - 0.1);
    r.port.throws = 1;
    r.run(0.1);
    CHECK_EQ(r.failures, 1);
    CHECK_EQ(r.port.sounding().size(), size_t(2));
}

TEST(Core_ASoundThatAlwaysFailsIsLeftAlone) {
    // Five errors in ten seconds would switch the whole feature off.
    Room r;
    r.tells(2, {Desk::sound(kBolt), Desk::sound(kGrip)}, r.port.time - 0.1);
    r.run(0.5);
    r.port.broken = kBolt;
    for (int i = 0; i < 20; i++) {
        r.tells(2, {Desk::sound(kBolt), Desk::sound(kGrip)}, r.port.time - 0.1);
        r.run(0.5);
    }
    CHECK_EQ(r.failures, 3);
    CHECK_EQ(r.core.counts().unknown, 17u);
    size_t grips = 0;
    for (const auto& [v, p] : r.port.voices) grips += p.sound.event == made_up(kGrip);
    CHECK_EQ(grips, size_t(21));
}

TEST(Core_SpeakersComeBack) {
    Room r;
    std::vector<Voice> first;
    for (int round = 0; round < 6; round++) {
        std::vector<Sound> many(20);
        for (size_t i = 0; i < many.size(); i++) {
            many[i] = Desk::sound(kBolt, r.port.shown[kHisGunId]);
            many[i].from = kHisGunId;
        }
        r.tells(2, many, r.port.time - 0.1);
        r.frame();
    }
    // More than there are speakers: the rest stands still.
    auto v = r.port.sounding();
    REQUIRE(v.size() == 120);
    std::array<int, kSpeakers> used{};
    int still = 0;
    for (Voice x : v)
        if (r.port.voice(x).speaker < 0) still++;
        else used[size_t(r.port.voice(x).speaker)]++;
    CHECK_EQ(still, 120 - kSpeakers);
    for (int u : used) CHECK_EQ(u, 1);
    for (Voice x : v) r.port.voice(x).over = true;
    r.frame();
    for (Voice x : v) CHECK(r.port.voice(x).forgotten);
    Sound s = Desk::sound(kBolt, r.port.shown[kHisGunId]);
    s.from = kHisGunId;
    r.tells(2, {s}, r.port.time - 0.1);
    r.frame();
    v = r.port.sounding();
    REQUIRE(v.size() == 1);
    CHECK(r.port.voice(v[0]).speaker >= 0);
}

TEST(Core_AHeapOfSoundsIsSpreadOverSomeFrames) {
    Room r;
    for (rep::PeerId p = 1; p < 4; p++) {
        std::vector<Sound> many;
        for (int i = 0; i < 40; i++) many.push_back(Desk::sound(kBolt, {float(i), float(p), 0}));
        r.tells(p, many, r.port.time - 0.1);
    }
    size_t before = 0, most = 0;
    for (int i = 0; i < 20; i++) {
        r.frame();
        const size_t n = r.port.sounding().size();
        most = std::max(most, n - before);
        before = n;
    }
    CHECK_EQ(before, size_t(120));
    CHECK_EQ(most, size_t(kMostInAFrame));
}

TEST(Core_AShortOneThatDoesNotEndIsEnded) {
    Room r;
    r.tells(2, {Desk::sound(kBolt)}, r.port.time - 0.1);
    r.run(kLongestShort - 1);
    REQUIRE(r.port.sounding().size() == 1);
    r.run(2);
    CHECK(r.port.sounding().empty());
    for (const auto& [v, p] : r.port.voices) CHECK(p.forgotten);
}

TEST(Core_AGameThatIsMuteDoesNoHarm) {
    Room r;
    r.port.mute = true;
    Sound s = Desk::sound(kBolt, r.port.shown[kHisGunId]);
    s.from = kHisGunId;
    for (int i = 0; i < 100; i++) r.tells(2, {s}, r.port.time - 0.1 + i * 0.001);
    r.run(1);
    CHECK(r.port.voices.empty());
    r.port.mute = false;
    r.tells(2, {s}, r.port.time - 0.1);
    r.frame();
    REQUIRE(r.port.sounding().size() == 1);
    CHECK(r.port.voice(r.port.sounding()[0]).speaker == 0);  // none was lost
}

// ---- only for the ears of the one who has made it

TEST(Core_WhatIsForHisOwnEars) {
    // He is hurt and dies while he claps his hand on the wall and his gun closes. In his own game the first three have no place: they would sound
    // here as if I had made them.
    Room r;
    const Vec3 body{5, 1, 0}, wall{4, 1.5f, 1};
    Sound bolt = Desk::sound(kBolt, r.port.shown[kHisGunId]);
    bolt.from = kHisGunId;
    r.tells(2, {Desk::sound(kPain, body), Desk::sound(kDying, body), Desk::sound(kHighFive, wall), bolt}, r.port.time - 0.1);
    r.frame();
    const auto v = r.port.sounding();
    REQUIRE(v.size() == 2);
    const auto &slap = r.port.voice(v[0]), &click = r.port.voice(v[1]);
    CHECK(slap.sound.event == made_up(kSlap));
    CHECK(distance(slap.at, wall) < 0.01f);
    CHECK_IN_RANGE(slap.sound.dials[Dial::Intensity], 0.29f, 0.31f);
    CHECK(click.sound.event == made_up(kBolt) && !click.sound.dials.any());
    CHECK(click.at == r.port.shown[kHisGunId]);
    CHECK_EQ(r.core.counts().heard, 2u);
    CHECK_EQ(r.core.counts().for_others, 1u);
    CHECK_EQ(r.core.counts().his_own, 2u);
    std::string figures;
    r.core.numbers(figures);
    CHECK_MSG(figures.find("for others 1, his own 2") != std::string::npos, "%s", figures.c_str());

    // My own I hear as ever. Of the clap he is told, his machine knows what to make of it; how I cry he is told in another way.
    CHECK(r.make(kPain, kHand) != 0);
    CHECK(r.make(kDying, kHand) != 0);
    r.port.nearby = {false, false, 0.05f};  // the wall is at my hand
    CHECK(r.make(kHighFive, 0, r.port.shown[kMyBody]) != 0);
    const auto told = r.told();
    REQUIRE(told.size() == 1);
    CHECK(told[0].event == made_up(kHighFive));
    CHECK_EQ(r.core.counts().his_own, 2u);
}

// ---- sounds of the mod's own

TEST(Core_SoundsOfTheModAreForEverybody) {
    Room r;
    r.core.play(made_up(kMenu), Vec3{1, 2, 3});
    r.core.play(made_up(kMenu), kGunId, 0);
    CHECK_EQ(r.port.sounding().size(), size_t(2));
    auto told = r.told();
    REQUIRE(told.size() == 2);
    CHECK(distance(told[0].at, {1, 2, 3}) < 0.01f);
    CHECK_EQ(told[1].from, kGunId);
    {
        const Quiet quiet;
        r.core.play(made_up(kMenu), Vec3{1, 2, 3});
    }
    CHECK_EQ(r.port.sounding().size(), size_t(3));
    CHECK(r.told().empty());
    r.core.play(made_up(kMenu), rep::EntityId(77), 0);  // it is not shown: nobody would know where
    CHECK_EQ(r.port.sounding().size(), size_t(3));

    r.port.here[0] = false;
    r.core.session_ended();
    r.core.play(made_up(kMenu), Vec3{});
    CHECK_EQ(r.port.sounding().size(), size_t(4));
    CHECK(r.told().empty());
    for (auto& [v, p] : r.port.voices) p.over = true;
    r.frame();  // it is tidied up without a session too
    for (const auto& [v, p] : r.port.voices) CHECK(p.forgotten);
}

// ---- enemies

TEST(Core_AnEnemySpeaksForWhoeverIsNear) {
    Room r;
    r.port.heads = {{rep::PeerId(0), {0, 0, 0}}, {rep::PeerId(2), {100, 0, 0}}};
    CHECK(r.core.in_earshot({39, 0, 0}));
    CHECK(!r.core.in_earshot({50, 0, 0}));
    CHECK(r.core.in_earshot({65, 0, 0}));  // near player 2, far from the host
}

TEST(Core_TheMusicRisesForTheOneWhoIsMeant) {
    Room host;
    host.core.goes_for(2);
    host.core.goes_for(0);  // the game does that by itself
    host.port.here[3] = false;
    host.core.goes_for(3);
    REQUIRE(host.port.sent.size() == 1);
    CHECK(host.port.sent[0].kind == game::kTension && host.port.sent[0].to.peer == 2);

    Room guest(2);
    guest.core.goes_for(1);
    CHECK(guest.port.sent.empty());
    guest.core.event(game::kTension, {}, 0, 0);
    guest.core.event(game::kTension, {}, 0, 0);
    guest.core.event(game::kTension, {}, 1, 0);  // only the host has enemies
    CHECK_EQ(guest.port.music, 0);               // not from inside the registry
    guest.frame();
    CHECK_EQ(guest.port.music, 2);
}
