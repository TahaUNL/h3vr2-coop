// Sounds that go on: they begin once, are turned, and end, whatever happens to their thing, to its owner and to the
// network. None may ever go on for ever.
#include "script_port.hpp"

using namespace coop;
using namespace coop::sound;

namespace {

using Is = Source::Is;
using What = News::What;

constexpr Object kMyHorn = 1, kFoe = 2, kShelf = 3;
constexpr rep::EntityId kHornId = 21, kFoeId = 22, kHisHornId = 23;

struct Room : Desk {
    explicit Room(rep::PeerId me = 0) : Desk(me) {
        port.objects = {{kMyHorn, thing(Is::Item, kHornId)}, {kFoe, thing(Is::Enemy, kFoeId, me == 0, 3)}, {kShelf, thing(Is::Machine, 0)}};
        port.owners = {{kHornId, me}, {kFoeId, rep::PeerId(0)}, {kHisHornId, rep::PeerId(2)}};
        port.shown = {{kHornId, {1, 1, 0}}, {kFoeId, {3, 1, 0}}, {kHisHornId, {5, 1, 0}}};
    }
    std::vector<News> news() {
        auto all = port.news_sent();
        port.sent.clear();
        return all;
    }
    static Sound horn(rep::EntityId from = kHisHornId) {
        Sound s = sound(kHorn, {5, 1, 0});
        s.from = from;
        return s;
    }
    /// Begins one of player 2 that is heard at once.
    Voice his_horn(u32 number = 1) {
        tells(2, goes(number, horn()), port.time - 0.2);
        frame();
        const auto v = port.sounding();
        REQUIRE(!v.empty());
        return v.back();
    }
};

}  // namespace

// ---- mine

TEST(Long_MineBeginsAndIsCut) {
    Room r;
    const Voice v = r.make(kHorn, kMyHorn);
    REQUIRE(v != 0);
    r.frame();
    auto n = r.news();
    REQUIRE(n.size() == 1);
    CHECK(n[0].what == What::Goes);
    CHECK(n[0].sound.event == made_up(kHorn));
    CHECK_EQ(n[0].sound.from, kHornId);
    const u32 number = n[0].number;
    r.run(1);
    CHECK(r.news().empty());
    CHECK(r.port.sounds_sent().empty());  // it is not told as a short one too
    r.game_stops(v);
    r.frame();
    n = r.news();
    REQUIRE(n.size() == 1);
    CHECK(n[0].what == What::Cut);
    CHECK_EQ(n[0].number, number);
    CHECK(r.port.voice(v).forgotten);
    r.run(20);
    CHECK(r.news().empty());
}

TEST(Long_MineEndsByItself) {
    Room r;
    const Voice v = r.make(kHorn, kMyHorn);
    r.frame();
    r.news();
    r.port.voice(v).over = true;
    r.frame();
    const auto n = r.news();
    REQUIRE(n.size() == 1);
    CHECK(n[0].what == What::Over);
    CHECK(r.port.voice(v).forgotten);
}

TEST(Long_MineIsSpokenOfAsLongAsItGoesOn) {
    Room r;
    r.make(kHorn, kMyHorn);
    r.run(21);
    const auto n = r.news();
    REQUIRE(n.size() == 5);
    for (const News& x : n) {
        CHECK(x.what == What::Goes);
        CHECK_EQ(x.number, n[0].number);
        CHECK(x.sound.event == made_up(kHorn));
    }
}

TEST(Long_WhatBeginsAndEndsInOneFrameIsNotTold) {
    Room r;
    const Voice v = r.make(kHorn, kMyHorn);
    r.game_stops(v);
    r.frame();
    CHECK(r.news().empty());
    CHECK(r.port.voice(v).forgotten);
    // Pressed again in the same frame: the first ends, the second begins.
    const Voice a = r.make(kHorn, kMyHorn);
    r.frame();
    r.news();
    r.game_stops(a);
    r.make(kHorn, kMyHorn);
    r.frame();
    const auto n = r.news();
    REQUIRE(n.size() == 2);
    CHECK(n[0].what == What::Cut && n[1].what == What::Goes);
    CHECK(n[0].number != n[1].number);
}

TEST(Long_TheGameHasNotPlayedIt) {
    Room r;
    const Answer a = r.core.asks({kMyHorn, Desk::sound(kHorn)});
    REQUIRE(a.play && a.follow != 0);
    r.core.follows(a.follow, 0);
    r.run(0.1);
    CHECK(r.news().empty());
    // The hook has not come to that: an exception of the game.
    r.core.asks({kMyHorn, Desk::sound(kHorn)});
    r.run(0.1);
    CHECK(r.news().empty());
}

TEST(Long_MyThingGoesToSomebodyElse) {
    // My game would never end it: the object is parked, its script does not run any more.
    for (rep::PeerId to : {rep::PeerId(2), rep::kNoPeer}) {
        Room r;
        const Voice v = r.make(kHorn, kMyHorn);
        r.run(0.5);
        r.news();
        r.port.owners[kHornId] = to;
        r.frame();
        const auto n = r.news();
        REQUIRE(n.size() == 1);
        CHECK(n[0].what == What::Cut);
        CHECK(r.port.voice(v).stopped);
        CHECK(r.port.voice(v).forgotten);
        r.game_stops(v);  // the game may still do it
        r.run(0.1);
        CHECK(r.news().empty());
    }
}

TEST(Long_NobodyIsLeftWhoWouldEndIt) {
    // Put away while it sounds: the game leaves its object asleep and the sound going.
    Room r;
    const Voice v = r.make(kHorn, kMyHorn);
    r.run(0.5);
    r.port.voice(v).stranded = true;
    r.run(1);
    CHECK(!r.port.voice(v).stopped);
    r.port.voice(v).stranded = false;  // taken out again
    r.run(3);
    CHECK(!r.port.voice(v).stopped);
    r.news();
    r.port.voice(v).stranded = true;
    r.run(kRingsOut + 0.1);
    CHECK(r.port.voice(v).stopped);
    const auto n = r.news();
    REQUIRE(!n.empty());
    CHECK(n.back().what == What::Cut);
}

TEST(Long_TurnsAreToldWithTheTick) {
    Room r;
    Sound s = Desk::sound(kSliding, {1, 0, 0});
    s.dials.set(Dial::DoorState, 0);
    const Voice v = r.make(s, kShelf);
    r.frame();
    auto n = r.news();
    REQUIRE(n.size() == 1);
    CHECK_EQ(n[0].sound.dials[Dial::DoorState], 0.0f);

    r.core.turned(v, Dial::Intensity, 0.3f);
    r.core.turned(v + 100, Dial::Intensity, 0.9f);  // music, or somebody else's
    r.now += kFrame;
    r.core.late(r.now, false);
    CHECK(r.news().empty());
    r.core.turned(v, Dial::Intensity, 0.5f);
    r.frame();
    n = r.news();
    REQUIRE(n.size() == 1);
    CHECK(n[0].what == What::Turned);
    CHECK_EQ(n[0].sound.dials[Dial::Intensity], 0.5f);
    r.run(1);
    CHECK(r.news().empty());  // nothing has changed

    // The last turn is what ends it: the others have to hear that before the end.
    r.core.turned(v, Dial::DoorState, 3);
    r.port.voice(v).over = true;
    r.now += kFrame;
    r.core.late(r.now, false);
    n = r.news();
    REQUIRE(n.size() == 2);
    CHECK(n[0].what == What::Turned && n[0].sound.dials[Dial::DoorState] == 3);
    CHECK(n[1].what == What::Over);
}

TEST(Long_ANewcomerIsToldWhatGoesOn) {
    Room r;
    r.port.here[3] = false;
    r.run(0.1);
    const Voice a = r.make(kHorn, kMyHorn);
    r.run(0.1);
    r.make(kVoice, kFoe);
    r.run(0.1);
    r.port.sent.clear();
    r.port.here[3] = true;
    r.frame();
    auto n = r.port.news_sent(3);
    REQUIRE(n.size() == 2);
    CHECK(n[0].what == What::Goes && n[1].what == What::Goes);
    CHECK(r.port.news_sent().empty());  // nobody else needs it
    r.port.sent.clear();
    r.run(1);
    CHECK(r.port.news_sent(3).empty());

    // He leaves and comes back.
    r.core.peer_left(3);
    r.port.here[3] = false;
    r.game_stops(a);
    r.run(0.1);
    r.port.sent.clear();
    r.port.here[3] = true;
    r.frame();
    CHECK_EQ(r.port.news_sent(3).size(), size_t(1));
}

TEST(Long_TooManyOfMine) {
    Room r;
    for (int i = 0; i < 70; i++) CHECK(r.make(kHorn, kMyHorn) != 0);
    r.frame();
    CHECK_EQ(r.news().size(), size_t(60));
    CHECK_EQ(r.core.counts().too_many, 10u);
}

TEST(Long_ADroneHumsBeforeItIsKnown) {
    // Its engine starts in its first frame; its entity comes a moment later.
    constexpr Object kDrone = 9;
    Room r;
    const Voice v = r.make(kVoice, kDrone);
    r.run(0.3);
    CHECK(r.news().empty());
    CHECK(!r.port.voice(v).forgotten);
    r.port.objects[kDrone] = thing(Is::Enemy, kFoeId, true, 2);
    r.run(0.1);
    auto n = r.news();
    REQUIRE(n.size() == 1);
    CHECK(n[0].what == What::Goes);
    CHECK_EQ(n[0].sound.from, kFoeId);
    CHECK_EQ(n[0].sound.part, 2);
    r.game_stops(v);
    r.frame();
    n = r.news();
    REQUIRE(n.size() == 1);
    CHECK(n[0].what == What::Cut);
}

TEST(Long_AStrangerIsNotAskedForEver) {
    // A merchant of my own talks: he will never be an enemy.
    constexpr Object kMerchant = 9;
    Room r;
    const Voice v = r.make(kVoice, kMerchant);
    r.run(kStranger + 0.2);
    CHECK(r.port.voice(v).forgotten);
    CHECK(!r.port.voice(v).stopped);
    const int looked = r.port.looked;
    r.run(5);
    CHECK_EQ(r.port.looked, looked);
    // One that ends before that, and one that sleeps: nobody stops it.
    const Voice a = r.make(kVoice, kMerchant), b = r.make(kVoice, kMerchant);
    r.port.voice(a).over = true;
    r.port.voice(b).stranded = true;
    r.frame();
    CHECK(r.port.voice(a).forgotten);
    r.run(5);
    CHECK(!r.port.voice(b).stopped);
    CHECK(r.news().empty());
    // On a guest's machine no enemy is ever his.
    Room g(1);
    const Voice c = g.make(kVoice, kMerchant);
    CHECK(g.port.voice(c).forgotten);
}

TEST(Long_WhatGoesOnBeforeAnybodyListens) {
    // The host opens his game to the others while a drone is flying and his horn sounds.
    Room r;
    std::array<Voice, 4> v;
    for (Voice& x : v) x = r.port.native();
    const auto opened = [&] {
        r.port.going = {{{kFoe, Desk::sound(kVoice)}, v[0]}, {{kMyHorn, Desk::sound(kHorn)}, v[1]}, {{0, Desk::sound(kSong)}, v[2]}, {{77, Desk::sound(kVoice)}, v[3]}};
    };
    opened();
    r.frame();
    CHECK(r.news().empty());  // it was asked for long ago
    CHECK_EQ(r.port.going.size(), size_t(4));
    r.core.world_opened();
    r.frame();
    auto n = r.news();
    REQUIRE(n.size() == 2);
    CHECK_EQ(n[0].sound.from, kFoeId);
    CHECK_EQ(n[1].sound.from, kHornId);
    CHECK(!r.port.voice(v[0]).forgotten);
    CHECK(r.port.voice(v[2]).forgotten);
    CHECK(!r.port.voice(v[2]).stopped);
    CHECK(!r.port.voice(v[3]).forgotten);  // it can turn out to be an enemy
    r.game_stops(v[0]);
    r.frame();
    n = r.news();
    REQUIRE(n.size() == 1);
    CHECK(n[0].what == What::Cut);
}

TEST(Long_OnlyThisFeatureStops) {
    // The others play on. They would hear my horn until nobody has spoken of it for long, and twice once it is told anew.
    Room r;
    const Voice mine = r.make(kHorn, kMyHorn);
    r.run(0.3);
    const auto begun = r.news();
    REQUIRE(begun.size() == 1);
    r.make(kHorn, kMyHorn);  // nobody has heard of this one yet
    r.core.session_ended(true);
    r.core.scene_leaving();
    auto n = r.news();
    REQUIRE(n.size() == 1);
    CHECK(n[0].what == What::Cut);
    CHECK_EQ(n[0].number, begun[0].number);
    CHECK(!r.port.voice(mine).stopped);
    const Voice still = r.port.native();
    r.port.going = {{{kMyHorn, Desk::sound(kHorn)}, still}};
    r.core.session_started();
    r.core.world_opened();
    r.frame();
    n = r.news();
    REQUIRE(n.size() == 1);
    CHECK(n[0].what == What::Goes);
    CHECK(n[0].number != begun[0].number);
}

TEST(Long_WhatMyGameHasBegunForSomebodyElseMeanwhile) {
    // While this feature was off the thing of a friend has made its noise here by itself, like everything of the game.
    constexpr Object kHisHorn = 4;
    Room r(1);
    r.port.objects[kHisHorn] = thing(Is::Item, kHisHornId, false);
    r.core.session_ended(true);
    r.core.scene_leaving();
    const Voice by_itself = r.port.native();
    r.port.going = {{{kHisHorn, Desk::sound(kHorn)}, by_itself}};
    r.core.session_started();
    r.core.world_opened();
    r.tells(2, Desk::goes(1, Room::horn()), r.port.time - 0.2);
    r.run(0.2);
    CHECK(r.port.voice(by_itself).stopped);
    CHECK_EQ(r.port.sounding().size(), size_t(1));
    CHECK(r.news().empty());
}

TEST(Long_AFailingStopDoesNotHoldUpTheOthers) {
    Room r;
    const Voice a = r.make(kHorn, kMyHorn), b = r.make(kHorn, kMyHorn);
    r.run(0.2);
    r.news();
    r.port.owners.erase(kHornId);
    r.port.throws = 1;
    r.frame();
    const auto n = r.news();
    CHECK_EQ(n.size(), size_t(2));  // both were told
    r.frame();
    CHECK(r.port.voice(a).stopped && r.port.voice(b).stopped);
    CHECK(r.port.voice(a).forgotten && r.port.voice(b).forgotten);
}

// ---- those of the others

TEST(Long_HisBeginsAndIsCut) {
    Room r;
    r.port.behind[2] = 0.2;
    const double made = r.port.time;
    r.tells(2, Desk::goes(1, Room::horn()), made);
    r.tells(2, Desk::ends(1, true), made + 1);
    r.run(0.15);
    CHECK(r.port.sounding().empty());
    r.run(0.1);
    REQUIRE(r.port.sounding().size() == 1);
    const Voice v = r.port.sounding()[0];
    CHECK(r.port.voice(v).speaker >= 0);
    CHECK(r.port.voice(v).at == r.port.shown[kHisHornId]);
    r.run(0.9);
    CHECK(!r.port.voice(v).stopped);
    r.run(0.1);
    CHECK(r.port.voice(v).stopped);
    CHECK(r.port.voice(v).forgotten);
    CHECK_EQ(r.core.counts().followed, 1u);
}

TEST(Long_HisHornFollowsHim) {
    Room r;
    const Voice v = r.his_horn();
    r.port.shown[kHisHornId] = {9, 1, 0};
    r.frame();
    CHECK((r.port.voice(v).at == Vec3{9, 1, 0}));
    // However far he goes: he may come back.
    r.port.shown[kHisHornId] = {900, 1, 0};
    r.run(1);
    CHECK(!r.port.voice(v).stopped);
}

TEST(Long_OneThatIsFarAwayIsBegunAllTheSame) {
    Room r;
    r.port.shown[kHisHornId] = {200, 0, 0};
    CHECK(r.his_horn() != 0);
}

TEST(Long_HisEndsByItself) {
    // It has ended for him. Here it began later and may ring out, but not for ever.
    Room r;
    Voice v = r.his_horn(1);
    r.tells(2, Desk::ends(1, false), r.port.time - 0.2);
    r.run(kRingsOn - 0.2);
    CHECK(!r.port.voice(v).stopped);
    r.run(0.3);
    CHECK(r.port.voice(v).stopped);

    v = r.his_horn(2);
    r.port.voice(v).over = true;  // here first
    r.run(6);
    CHECK(r.port.voice(v).forgotten);
    r.tells(2, Desk::goes(2, Room::horn()), r.port.time - 0.2);  // he still hears it: that is no reason to begin again
    r.run(1);
    CHECK(r.port.sounding().empty());
    r.tells(2, Desk::ends(2, false), r.port.time - 0.2);
    r.run(1);
    CHECK_EQ(r.core.counts().followed, 2u);
}

TEST(Long_WithoutAWordItEnds) {
    Room r;
    const Voice v = r.his_horn();
    r.run(kNoWord - 0.5);
    CHECK(!r.port.voice(v).stopped);
    r.tells(2, Desk::goes(1, Room::horn()), r.port.time);
    r.run(kNoWord - 0.5);
    CHECK(!r.port.voice(v).stopped);
    r.run(1);
    CHECK(r.port.voice(v).stopped);
    CHECK_EQ(r.core.counts().given_up, 1u);
    CHECK_EQ(r.core.counts().followed, 1u);
}

TEST(Long_HisThingIsNotHisAnyMore) {
    // I have taken it, or it has ended: it falls silent here at once, before he says so.
    for (rep::PeerId to : {rep::PeerId(0), rep::PeerId(3), rep::kNoPeer}) {
        Room r;
        const Voice v = r.his_horn();
        r.port.owners[kHisHornId] = to;
        r.frame();
        CHECK(r.port.voice(v).stopped);
        r.tells(2, Desk::goes(1, Room::horn()), r.port.time - 0.2);  // his word was under way
        r.run(0.5);
        CHECK(r.port.sounding().empty());
        r.tells(2, Desk::ends(1, true), r.port.time - 0.2);
        r.run(0.5);
        CHECK(r.port.sounding().empty());
    }
}

TEST(Long_HeLeaves) {
    Room r;
    const Voice v = r.his_horn();
    r.tells(2, Desk::goes(2, Room::horn()), r.port.time);
    r.tells(2, {Desk::sound(kBolt)}, r.port.time);
    r.core.peer_left(2);
    r.frame();
    CHECK(r.port.voice(v).stopped && r.port.voice(v).forgotten);
    r.run(1);
    CHECK(r.port.sounding().empty());
}

TEST(Long_NothingIsHeardOfHim) {
    Room r;
    const Voice v = r.his_horn();
    r.core.peer_silent(2, true);
    r.frame();
    CHECK(r.port.voice(v).stopped);
    r.run(1);
    CHECK(r.port.sounding().empty());
    // He is back and still holds the button.
    r.core.peer_silent(2, false);
    r.frame();
    CHECK(r.port.sounding().empty());
    r.tells(2, Desk::goes(1, Room::horn()), r.port.time - 0.2);
    r.frame();
    CHECK_EQ(r.port.sounding().size(), size_t(1));
    r.tells(2, Desk::ends(1, true), r.port.time - 0.2);
    r.frame();
    CHECK(r.port.sounding().empty());
}

TEST(Long_NothingIsHeardOfTheHost) {
    // Whatever another guest says comes through him.
    Room r(1);
    const Voice v = r.his_horn();
    r.core.peer_silent(0, true);
    r.frame();
    CHECK(r.port.voice(v).stopped);
    r.core.peer_silent(0, false);
    r.tells(2, Desk::goes(1, Room::horn()), r.port.time - 0.2);
    r.frame();
    CHECK_EQ(r.port.sounding().size(), size_t(1));
    r.core.peer_silent(3, true);  // that is about somebody else
    r.frame();
    CHECK_EQ(r.port.sounding().size(), size_t(1));
}

TEST(Long_BeginningAndEndArriveTogether) {
    // After a gap in the network: what is over is not begun any more.
    for (bool cut : {true, false}) {
        Room r;
        r.tells(2, Desk::goes(1, Room::horn()), r.port.time - 2);
        r.tells(2, Desk::ends(1, cut), r.port.time - 1);
        r.run(0.1);
        CHECK(r.port.voices.empty());
        // What still goes on is, however late.
        r.tells(2, Desk::goes(2, Room::horn()), r.port.time - 2);
        r.frame();
        CHECK_EQ(r.port.sounding().size(), size_t(1));
    }
}

TEST(Long_TheOrderIsThatOfTheSender) {
    // His clock was set back a little between the two.
    Room r;
    r.port.behind[2] = 0.1;
    r.tells(2, Desk::goes(1, Room::horn()), r.port.time + 0.02);
    r.tells(2, Desk::ends(1, true), r.port.time + 0.01);
    r.run(0.5);
    CHECK(r.port.sounding().empty());
    // Somebody else does not wait for that.
    r.tells(2, Desk::goes(2, Room::horn()), r.port.time + 5);
    Sound shelf = Desk::sound(kSliding, {1, 0, 0});
    r.tells(3, Desk::goes(1, shelf), r.port.time);
    r.run(0.3);
    CHECK_EQ(r.port.sounding().size(), size_t(1));
}

TEST(Long_TurnsAreHeard) {
    Room r;
    Sound s = Room::horn();
    s.dials.set(Dial::Intensity, 0.5f);
    r.tells(2, Desk::goes(1, s), r.port.time);
    News t{1, What::Turned, {}};
    t.sound.dials.set(Dial::Pitch, 0.75f);
    r.tells(2, t, r.port.time + 0.2);
    r.run(0.15);
    REQUIRE(r.port.sounding().size() == 1);
    const Voice v = r.port.sounding()[0];
    CHECK(r.port.voice(v).turned.empty());
    CHECK_EQ(r.port.voice(v).sound.dials[Dial::Intensity], 0.5f);
    r.run(0.2);
    CHECK_EQ(r.port.voice(v).turned.at(Dial::Pitch), 0.75f);
    CHECK_EQ(r.port.voice(v).turned.size(), size_t(1));
}

TEST(Long_TheWorldEnds) {
    for (int how = 0; how < 3; how++) {
        Room r;
        const Voice his = r.his_horn();
        const Voice mine = r.make(kHorn, kMyHorn);
        r.tells(2, {Desk::sound(kBolt)}, r.port.time);
        r.run(0.3);
        r.news();
        r.port.throws = how == 2;
        try {
            if (how == 0) r.core.world_opened();
            if (how == 1) r.core.scene_leaving();
            if (how == 2) r.core.session_ended();
        } catch (const std::runtime_error&) {
        }
        r.port.throws = 0;
        CHECK(r.port.voice(his).stopped);
        CHECK(!r.port.voice(mine).stopped);  // that is the game's own business
        for (const auto& [v, p] : r.port.voices) CHECK(p.forgotten);
        r.run(kWord * 2);
        CHECK(r.news().empty());
    }
}

TEST(Long_TheSameMadeByMyOwnGame) {
    // A shelf that every machine moves by itself although one of them tells it: once is enough.
    Room r;
    Sound s = Desk::sound(kSliding, {1, 0, 0});
    r.make(s, kShelf);
    r.tells(2, Desk::goes(1, s), r.port.time);
    r.run(0.5);
    CHECK_EQ(r.core.counts().twice, 1u);
    CHECK_EQ(r.core.counts().followed, 0u);
}
