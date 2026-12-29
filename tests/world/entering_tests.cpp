// Coming into a world, leaving it, and everything that can be wrong about it.
#include <chrono>
#include <cstdlib>
#include <new>

#include "party.hpp"

using namespace world_test;

TEST(World_AnotherLevelIsNotPlayed) {
    Warnings warnings;
    Party p(3);
    p.host().go_to(3);
    Machine& wrong = p.join(1);
    wrong.after_build = [](MadeUp& level) { level.build(4711, 12, false); };
    Machine& right = p.join(2);
    REQUIRE(p.until([&] { return right.playing(); }));
    p.run(3);
    CHECK_EQ(int(wrong.world.level()), int(Level::Different));
    CHECK(!wrong.world.level_ready());
    CHECK_EQ(int(p.host().world.level_of(1)), int(Level::Different));
    CHECK_EQ(int(p.host().world.level_of(2)), int(Level::Same));
    CHECK_EQ(int(p.host().world.level_of(3)), int(Level::Unknown));
    // Nothing of the host's is put into this level, and nothing of it reaches the host.
    for (int i : p.host().level.all(Class::Breakable)) p.host().level.damage(i);
    for (int i : wrong.level.all(Class::FuseBox)) wrong.level.damage(i);
    p.run(2);
    CHECK_EQ(wrong.level.applies, 0);
    for (int i : p.host().level.all(Class::FuseBox)) CHECK_EQ(p.host().says(i), 0u);
    // The next level is the same again.
    wrong.after_build = nullptr;
    p.host().go_to(5);
    REQUIRE(p.everybody_plays());
    CHECK_EQ(int(p.host().world.level_of(1)), int(Level::Same));
    REQUIRE(p.calm());
    p.compare("in the next level");
}

TEST(World_NotQuiteTheSameLevelIsSetRight) {
    // Types of lasers that were drawn by each machine for itself, a lamp that is missing, a cube too many gone.
    Warnings warnings;
    Party p(3);
    p.host().go_to(3);
    int lamp = -1;
    Machine& m = p.join(1);
    m.after_build = [&](MadeUp& level) {
        for (int i : level.all(Class::LaserFrame)) level.things[size_t(i)].v[0] = 4 - level.things[size_t(i)].v[0];
        lamp = level.all(Class::Breakable).back();
        level.things[size_t(lamp)].there = false;
    };
    REQUIRE(p.everybody_plays());
    CHECK_EQ(int(m.world.level()), int(Level::Repaired));
    REQUIRE(p.calm());
    for (int i : m.level.all(Class::LaserFrame)) CHECK_EQ(m.says(i), p.host().says(i));
    CHECK_EQ(m.world.props().counters().wishes, 0u);
    p.host().level.damage(lamp);  // of a thing that he does not have
    m.level.damage(m.level.all(Class::Breakable)[0]);
    REQUIRE(p.calm());
    CHECK_EQ(p.host().says(p.host().level.all(Class::Breakable)[0]), 1u);
    CHECK(m.level.problems.empty());
}

TEST(World_HostChangesLevel_NothingOfTheOldOneIsLeft) {
    Played l(3);
    for (int round = 0; round < 6; round++) {
        l.host().level.press(l.heavy_door());
        l.at(1).level.damage(l.at(1).level.all(Class::Breakable)[0]);
        l.at(2).level.things[size_t(l.at(2).level.all(Class::Lever)[0])].pull = 1;
        l.host().go_to(u32(100 + round), 6 + round);
        l.run(0.1 * round);
        if (round == 3) l.host().go_to(77);  // changes his mind on the way
        REQUIRE(l.everybody_plays());
        l.still_as_the_host("in the new level");
        for (int i : l.host().level.all(Class::Breakable)) CHECK_EQ(l.host().says(i), 0u);
    }
}

TEST(World_NextWorldOpens_WhatWasBorrowedIsGivenBackAtOnce) {
    // It takes him a few seconds to go there too. Meanwhile his old level belongs to him.
    Played l(2);
    const int i = l.host().level.all(Class::Lever)[0];
    l.at(1).level.things[size_t(i)].pull = 0.5f;
    l.at(2).travel_time = 3;
    l.at(2).punctual = true;
    l.run(1);
    REQUIRE(l.at(2).level.things[size_t(i)].driven);
    l.host().go_to(77);
    l.run(0.3);
    MadeUp& his = l.at(2).level;
    REQUIRE(his.standing());
    CHECK(!his.things[size_t(i)].driven);
    for (const Thing& t : his.things) CHECK(!t.still);
    for (int c : his.all(Class::Crate)) CHECK(his.things[size_t(c)].there);  // they do not vanish before his eyes
    his.things[size_t(i)].pull = 1;
    l.run(1);
    CHECK_EQ(his.things[size_t(i)].pulled, 1);
    REQUIRE(l.everybody_plays());
    l.still_as_the_host("in the new level");
}

TEST(World_NextWorldInTheSameScene) {
    // Nothing is loaded again: what was opened stays open, and nobody gets his crates twice.
    Played l;
    l.each([](Machine& m) { m.stays_in_scene = true; });
    const int d = l.heavy_door();
    l.host().level.press(d);
    REQUIRE(l.calm());
    const size_t crates = l.at(1).level.all(Class::Crate).size();
    for (int round = 0; round < 3; round++) {
        l.host().go_to(1);
        REQUIRE(l.everybody_plays());
        l.still_as_the_host("in the same scene again");
        CHECK_EQ(l.at(1).says(d), 1u);
        for (int m : {1, 2}) {
            size_t there = 0;
            for (int c : l.at(m).level.all(Class::Crate)) there += l.at(m).level.things[size_t(c)].there;
            CHECK_EQ(there, crates);
        }
        l.at(1).level.things[size_t(l.host().level.all(Class::Lever)[0])].pull = 0.4f;
        l.run(0.5);
        l.at(1).level.things[size_t(l.host().level.all(Class::Lever)[0])].pull = -1;
    }
}

TEST(World_LargeLevel_ListInPieces_AndEverythingDestroyedAtOnce) {
    Played l(2, {.latency = 0.03, .loss = 0.05}, 4);
    l.host().go_to(9, 300);
    REQUIRE(l.everybody_plays(60));
    const rep::Entity* list = nullptr;
    l.at(1).registry->each(coop::game::kProp, [&](rep::Entity& e) {
        if (PropInfo info; read(e.info(), info) && !info.key) list = &e;
    });
    REQUIRE(list != nullptr);
    CHECK_EQ(list->state(value_field(0)).size(), kListPiece);
    CHECK(!list->state(value_field(1)).empty());
    REQUIRE(l.calm(60));
    l.compare("in a very large level");
    int destroyed = 0;
    for (Class c : {Class::Breakable, Class::FuseBox, Class::NaniteCube, Class::Bar, Class::SoundSensor})
        for (int i : l.at(1).level.all(c)) {
            l.at(1).level.damage(i);
            destroyed++;
        }
    for (Class c : {Class::CoilPort, Class::PopTarget})
        for (int i : l.at(1).level.all(c)) {
            l.at(1).level.toggle(i);
            destroyed++;
        }
    CHECK_MSG(destroyed > 2000, "%d", destroyed);  // more than one message
    REQUIRE(l.calm(120));
    l.compare("after everything was destroyed at once");
    CHECK_EQ(l.at(1).world.props().counters().wishes, l.host().world.props().counters().handled);
    for (int i : l.host().level.all(Class::Breakable)) CHECK_EQ(l.host().says(i), 1u);
    CHECK_EQ(l.at(1).world.props().counters().wishes_refused, 0u);
}

TEST(World_SceneGoesBeforeTheNewWorldOpens) {
    // The things of the old scene are destroyed while the registry still speaks about them.
    Played l(1);
    l.host().level.press(l.heavy_door());
    REQUIRE(l.calm());
    l.host().world.level_goes();
    size_t left = 0;
    l.host().registry->each(coop::game::kProp, [&](rep::Entity&) { left++; });
    l.host().registry->each(coop::game::kCrate, [&](rep::Entity&) { left++; });
    CHECK_EQ(left, size_t(0));
    CHECK(!l.host().world.ready());
    l.run(1);
    CHECK(l.at(1).level.problems.empty());
}

TEST(World_AllThingsVanishWithTheScene_NobodyTakesThatForADeed) {
    Played l(1);
    const u64 before = l.host().registry->stats().operations;
    l.host().level.vanish();
    l.at(1).level.vanish();
    l.run(1);
    CHECK_EQ(l.host().registry->stats().operations, before);
    CHECK_EQ(l.at(1).world.props().counters().wishes, 0u);
}

TEST(World_SwitchedOffAndOnAgainAtTheHost) {
    Played l;
    const int d = l.heavy_door();
    const std::vector<int> lamps = l.host().level.all(Class::Breakable);
    l.host().level.press(d);
    for (size_t i = 0; i < lamps.size(); i += 2) l.at(1).level.damage(lamps[i]);
    l.at(2).level.things[size_t(l.host().level.all(Class::Lever)[0])].pull = 0.6f;
    REQUIRE(l.until([&] { return l.host().says(d) == 1 && l.host().says(lamps[0]) == 1; }, 2));
    l.host().switch_off();
    l.host().level.press(d);
    l.at(1).level.press(l.free_door());
    l.at(2).level.things[size_t(l.host().level.all(Class::Lever)[0])].pull = -1;
    l.run(8);
    l.host().switch_on();
    l.run(0.5);
    l.still_as_the_host("after it is on again");
    CHECK_EQ(l.at(1).says(d), 0u);
    l.at(2).level.press(d);
    l.still_as_the_host("and it works");
    CHECK_EQ(l.host().says(d), 1u);
    l.join(3);
    REQUIRE(l.everybody_plays());
    l.still_as_the_host("also for who comes later");
    for (int m : {1, 2, 3}) CHECK_EQ(int(l.at(m).world.level()), int(Level::Same));
}

TEST(World_SwitchedOffAtTheHost_TheOthersPlayOnForThemselves) {
    Played l;
    const int heavy = l.heavy_door(), light = l.free_door();
    const std::vector<int> lamps = l.host().level.all(Class::Breakable);
    l.host().switch_off();
    l.run(0.5);
    // Nobody answers any more. A door that he has opened must not fall shut before him, and the others close by themselves.
    l.at(1).level.press(heavy);
    l.at(2).level.press(light);
    l.at(2).level.damage(lamps[0]);
    l.at(1).level.trip_alarm(true, {1, 1, 1});
    l.run(1);
    CHECK(l.at(1).level.siren.active);
    CHECK_EQ(l.at(2).says(light), 1u);
    l.run(8);
    CHECK_EQ(l.at(1).says(heavy), 1u);
    CHECK_EQ(l.at(2).says(heavy), 0u);
    CHECK_EQ(l.at(2).says(light), 0u);
    CHECK_EQ(Warnings::with("no answer"), 0);
    // With him everything is as it is at his place again. What is broken stays broken, for all.
    l.host().switch_on();
    l.run(0.5);
    l.still_as_the_host("after it is on again");
    CHECK_EQ(l.at(1).says(heavy), 0u);
    CHECK_EQ(l.host().says(lamps[0]), 1u);
}

TEST(World_SwitchedOffAtTheHost_WhoComesThenPlaysForHimself) {
    Played l(1);
    const std::vector<int> lamps = l.host().level.all(Class::Breakable);
    l.host().switch_off();
    l.run(0.5);
    Machine& late = l.join(2);
    REQUIRE(l.until([&] { return late.playing(); }, 15));  // nobody waits for ever
    late.level.damage(lamps[1]);
    l.host().level.damage(lamps[2]);
    l.run(1);
    CHECK_EQ(l.host().says(lamps[1]), 0u);
    l.host().switch_on();
    l.run(0.5);
    l.still_as_the_host("after it is on again");
    CHECK_EQ(l.at(1).says(lamps[1]), 1u);
    CHECK_EQ(late.says(lamps[2]), 1u);
}

TEST(World_SwitchedOffAndOnAgainAtTheHost_WhatIsGoneIsGoneForWhoComesLater) {
    // Cubes, bars and sensors leave nothing behind. Whoever joins has them standing in the way of his own level.
    Played l(1);
    int gone = 0;
    for (Class c : {Class::NaniteCube, Class::Bar, Class::SoundSensor})
        for (int i : l.host().level.all(c)) l.at(1).level.damage(i), gone++;
    REQUIRE(gone > 10);
    l.still_as_the_host("after everything was destroyed");
    l.host().switch_off();
    l.run(1);
    l.host().switch_on();
    l.run(0.5);
    l.still_as_the_host("after it is on again");
    l.join(2);
    REQUIRE(l.everybody_plays());
    l.still_as_the_host("for who comes later");
}

TEST(World_SwitchedOffAndOnAgainAtAGuest) {
    Played l;
    const int d = l.heavy_door();
    for (int i : l.host().level.all(Class::NaniteCube)) l.at(1).level.damage(i);
    REQUIRE(l.calm());
    const std::vector<int> lamps = l.host().level.all(Class::Breakable);
    l.at(1).switch_off();
    l.host().level.press(d);
    l.at(1).level.damage(lamps[0]);
    l.run(2);
    CHECK_EQ(l.at(1).says(d), 0u);
    l.at(1).switch_on();
    l.run(0.5);
    CHECK_EQ(int(l.at(1).world.level()), int(Level::Same));
    l.still_as_the_host("after it is on again");
    CHECK_EQ(l.at(1).says(d), 1u);
    CHECK_EQ(l.at(2).says(lamps[0]), 1u);  // what he has broken meanwhile nobody can make whole
    l.at(1).level.press(l.free_door());
    l.still_as_the_host("and it works");
}

TEST(World_SwitchedOnForTheFirstTimeInTheMiddleOfALevel) {
    // Most of what is destroyed when it is used up is not there any more when he looks at his level. It is the same level
    // all the same.
    Played l;
    const int d = l.heavy_door();
    const std::vector<int> cubes = l.host().level.all(Class::NaniteCube);
    CHECK(cubes.size() * 10 > l.host().level.things.size());
    Machine& late = l.join(3);
    late.asleep = true;
    REQUIRE(l.until([&] { return late.level.standing(); }, 5));
    for (int i : cubes) l.at(1).level.damage(i), late.level.damage(i);
    l.host().level.press(d);
    l.run(1);
    late.switch_on();
    REQUIRE(l.everybody_plays());
    CHECK_EQ(int(late.world.level()), int(Level::Repaired));
    l.still_as_the_host("after it was switched on");
    CHECK_EQ(late.says(d), 1u);
}

/// He has played alone without the mod for a while, and then opens his game where he stands. What he has broken, used up and opened by
/// then a friend finds broken, used up and open, because the list is that of the beginning. Without a look at the beginning whatever is
/// destroyed when it is used up would stand whole at the friend's.
TEST(Watch_BrokenBeforeTheHostOpens) {
    Warnings warnings;
    std::vector<u64> states[2];
    for (const bool slept : {true, false}) {
        Party p(9);
        Machine& host = p.host();
        host.go_to(9);
        host.asleep = slept;
        REQUIRE(p.until([&] { return host.level.standing(); }, 10));
        if (slept) host.watch();
        p.run(2);
        const std::vector<int> cubes = host.level.all(Class::NaniteCube), lamps = host.level.all(Class::Breakable), doors = host.level.all(Class::Door);
        REQUIRE(cubes.size() > 6 && lamps.size() > 2);
        for (Class c : {Class::Bar, Class::SoundSensor})
            for (int i : host.level.all(c)) host.level.damage(i);
        for (size_t i = 0; i < cubes.size(); i += 2) host.level.damage(cubes[i]);
        host.level.damage(lamps[1]);
        int heavy = -1;  // stays as it is
        for (int d : doors)
            if (host.level.things[size_t(d)].close_after == 0) heavy = d;
        REQUIRE(heavy >= 0);
        host.level.press(heavy);
        p.run(2);
        if (slept) host.switch_on();
        p.run(1);
        Machine& guest = p.join(1);
        REQUIRE(p.everybody_plays());
        CHECK(p.until([&] { return p.at(1).says(heavy) == 1 && p.at(1).says(lamps[1]) == 1; }, 3));
        CHECK_EQ(int(guest.world.level()), int(Level::Same));  // the same list, and not one that has to be set right
        for (size_t i = 0; i < host.level.things.size(); i++) {
            const Class c = host.level.things[i].found.cls;
            if (c == Class::Crate) continue;
            const u64 mine = host.level.things[i].there ? host.says(int(i)) : 77, his = guest.level.things[i].there ? guest.says(int(i)) : 77;
            CHECK_MSG(mine == his, "%s %d: %llu at the host's, %llu at the friend's", rules_of(c).name, int(i), static_cast<unsigned long long>(mine), static_cast<unsigned long long>(his));
            states[slept].push_back(his);
        }
    }
    CHECK(states[0] == states[1]);  // as if he had had it on from the beginning
}

TEST(World_HostWithoutThisFeature_GuestsPlayAllTheSame) {
    Warnings warnings;
    Party p(3);
    p.host().asleep = true;
    p.host().go_to(3);
    p.host().opens_without_list = true;
    Machine& m = p.join(1);
    REQUIRE(p.until([&] { return m.registry->in_world(); }));
    p.run(5);
    CHECK(!m.world.level_ready());
    CHECK(p.until([&] { return m.world.level_ready(); }, 8));
    CHECK_EQ(int(m.world.level()), int(Level::Unknown));
    m.level.press(m.level.all(Class::Door)[0]);
    p.run(2);
    CHECK_EQ(m.level.applies, 0);
}

TEST(World_Hub_OnlyDoorsAndTargetsAndLeversAreShared) {
    Warnings warnings;
    Party p(3);
    p.host().hub = true;
    p.host().go_to(3);
    p.join(1).hub = true;
    REQUIRE(p.everybody_plays());
    MadeUp &h = p.host().level, &g = p.at(1).level;
    // A door that is locked by a quest of the host, and slots, lasers, fuses that depend on each player's save.
    int d = -1;
    for (int i : h.all(Class::Door))
        if (h.things[size_t(i)].close_after == 0) d = i;
    REQUIRE(d >= 0);
    h.set(d, door::kLocked, 1);
    h.damage(h.all(Class::FuseBox)[0]);
    h.card(h.all(Class::CardSlot)[0]);
    p.run(1);
    CHECK_EQ(g.things[size_t(d)].v[door::kLocked], 0u);
    CHECK_EQ(p.at(1).says(h.all(Class::FuseBox)[0]), 0u);
    CHECK_EQ(p.at(1).says(h.all(Class::CardSlot)[0]), 0u);
    // It opens for all, although it is locked for the host.
    REQUIRE(g.press(d));
    CHECK(p.until([&] { return h.things[size_t(d)].v[door::kOpen] == 1; }, 1));
    g.things[size_t(g.all(Class::Lever)[0])].pull = 1;
    p.run(1);
    CHECK(h.things[size_t(h.all(Class::Lever)[0])].where > 0.9f);
    CHECK(h.problems.empty() && g.problems.empty());
}

TEST(World_WithoutASession_NothingIsTouched) {
    MadeUp level;
    World world(level);
    level.build(3, 12, true);
    world.level_stands(level.survey(), false, true);
    CHECK(world.ready());
    CHECK(world.level_ready());
    CHECK_EQ(int(world.level()), int(Level::Same));
    for (int i : level.all(Class::Door)) level.press(i);
    for (int f = 0; f < 200; f++) {
        world.update({f / 72.0, 1 / 72.0f});
        level.play(1 / 72.0);
        world.late({f / 72.0, 1 / 72.0f});
    }
    CHECK_EQ(level.reads + level.applies, 0);
    CHECK(level.problems.empty());
    // Things have their names all the same, for features that want to remember something about them.
    std::set<Key> names;
    for (int i = 0; i < world.props().size(); i++)
        if (world.props().thing(i).cls != Class::Crate) names.insert(world.key_of(i));
    CHECK_EQ(names.size(), level.things.size() - level.all(Class::Crate).size());
    CHECK_EQ(world.thing_of(world.key_of(5)), 5);
    CHECK(world.may_start_alarm(true, {}));
    CHECK(world.may_open_airlock(level.number_of(level.all(Class::Airlock)[0])));
    // What another feature wants to be done is done, here only.
    const int door = level.number_of(level.all(Class::FuseBox)[0]);
    CHECK(world.propose(world.key_of(door), 1, 0));
    CHECK_EQ(level.applies, 1);
    world.level_goes();
    CHECK(!world.ready());
    CHECK_EQ(world.key_of(5), 0u);
}

TEST(World_NonsenseFromOthersDoesNothing) {
    Played l(1);
    std::mt19937 r(5);
    const rep::EventKind kinds[] = {coop::game::kPropose, coop::game::kAlarmAsk, coop::game::kScanned, coop::game::kShot};
    const auto before = [&](Machine& m) {
        std::vector<Values> v;
        for (const Thing& t : m.level.things) v.push_back(t.v);
        return v;
    };
    const auto host = before(l.host()), guest = before(l.at(1));
    for (int i = 0; i < 30000; i++) {
        std::vector<u8> bytes(r() % 40);
        for (u8& b : bytes) b = u8(r());
        const rep::EventKind kind = kinds[r() % 4];
        l.host().world.event(kind, bytes, PeerId(1 + r() % 3));
        if (kind != coop::game::kAlarmAsk) l.at(1).world.event(kind, bytes, PeerId(r() % 4));
        if (i % 100 == 0) l.frame();
    }
    l.run(1);
    l.host().level.siren = {};
    l.run(1);
    CHECK(before(l.host()) == host);
    CHECK(before(l.at(1)) == guest);
    CHECK(l.host().level.problems.empty() && l.at(1).level.problems.empty());
}

TEST(World_WishesOutsideOfWhatIsPossibleAreIgnored) {
    Played l(1);
    const int laser = l.host().level.all(Class::LaserFrame)[0], slot = l.host().level.all(Class::CardSlot)[0];
    const auto wish = [&](Key key, u8 which, u64 value) {
        std::array<u8, 32> memory;
        Writer w(memory);
        w.varint(900000);
        write(w, Wish{key, which, value});
        l.host().world.event(coop::game::kPropose, w.bytes(), 1);
    };
    const Key laser_key = l.host().world.key_of(l.host().number(laser)), slot_key = l.host().world.key_of(l.host().number(slot));
    const u64 was = l.host().says(laser);
    wish(laser_key, 0, 5);
    wish(laser_key, 1, 1);
    wish(slot_key, 0, 2);
    wish(slot_key, 200, 1);
    l.host().level.card(slot);
    l.run(0.5);
    wish(slot_key, 0, 0);  // nothing accepted becomes free again
    l.run(0.5);
    CHECK(l.host().says(laser) == was || l.host().level.things[size_t(slot)].laser == laser);
    CHECK_EQ(l.host().says(slot), 1u);
    CHECK_EQ(l.host().world.props().thing(l.host().number(slot)).values[0].truth, 1u);
    CHECK(l.host().level.problems.empty());
}

TEST(World_EverythingIsLookedAtFourTimesASecond_NearThingsInEveryFrame) {
    for (double hz : {24.0, 72.0, 120.0}) {
        MadeUp level;
        World world(level);
        Warnings warnings;
        Net net(1);
        struct Silent final : rep::Listener {
        } listener;
        const auto registry = rep::Replicator::create(net.open(0), listener, kKinds);
        registry->open_world({});
        level.build(3, 60, true);
        level.head_at = level.things[0].found.at;
        world.level_stands(level.survey(), false, true);
        world.session_started(*registry);
        double now = 0;
        const auto frame = [&] {
            now += 1 / hz;
            world.update({now, float(1 / hz)});
            world.late({now, float(1 / hz)});
        };
        frame();
        for (int i = 0; i < int(hz); i++) frame();
        level.looked.clear();
        level.count_looks = true;
        const double span = 0.27;
        const int frames = int(span * hz + 0.999);
        for (int i = 0; i < frames; i++) frame();
        size_t shared = 0, near = 0, far = 0;
        for (int i = 0; i < world.props().size(); i++) {
            const Props::Thing& t = world.props().thing(i);
            const auto values = rules_of(t.cls).values;
            if (values.empty() || values[0].own_part) continue;
            shared++;
            CHECK_MSG(level.looked[i] >= 1, "%s %d was not looked at", rules_of(t.cls).name, i);
            if (t.near) {
                near++;
                CHECK_EQ(level.looked[i], frames);
            } else {
                far += size_t(level.looked[i]);
            }
        }
        CHECK(near > 3 && near < shared / 2);
        CHECK_MSG(double(far) < 1.4 * double(shared), "%d looks at %d things", int(far), int(shared));
    }
}

TEST(World_CostOfAFrame) {
    Played l(3, {.latency = 0.02}, 21);
    l.host().go_to(5, 160);
    REQUIRE(l.everybody_plays(60));
    REQUIRE(l.calm(60));
    for (int i : {0, 1}) {
        Machine& m = l.at(i);
        const int things = m.world.props().size();
        const int frames = 3000;
        const auto start = std::chrono::steady_clock::now();
        double now = m.now();
        for (int f = 0; f < frames; f++) {
            now += Party::kFrame;
            m.world.update({now, float(Party::kFrame)});
            m.world.late({now, float(Party::kFrame)});
        }
        const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count() / frames;
        std::printf("    machine %d: %d things, %.1f us a frame\n", i, things, us);
        CHECK(things > 1500);
        CHECK(kSlowBuild || us < 200);
    }
}
