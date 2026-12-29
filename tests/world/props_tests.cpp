// The loop over all things: who acts, who decides, who follows.
#include "party.hpp"

using namespace world_test;

TEST(World_GuestOpensDoor_AtOnceForHimThenForAll) {
    Played l;
    const int d = l.free_door();
    REQUIRE(l.at(1).level.press(d));
    l.frame();
    CHECK_EQ(l.at(1).says(d), 1u);
    CHECK_EQ(l.host().says(d), 0u);
    CHECK(l.until([&] { return l.everybody_says(d, 1); }, 0.5));
    // The host's clock closes it, once, for everybody.
    CHECK(l.until([&] { return l.everybody_says(d, 0); }, 3));
    l.still_as_the_host("after the door has closed");
    CHECK_EQ(l.made(1, d), 1);  // closed by the mod; his own opening was his own
    CHECK_EQ(l.made(2, d), 2);
    CHECK_EQ(l.made(0, d), 1);  // the wish; the closing was the host's own game
}

TEST(World_HostOpensDoor_EverybodyFollows) {
    Played l;
    const int d = l.heavy_door();
    l.host().level.press(d);
    CHECK(l.until([&] { return l.everybody_says(d, 1); }, 0.5));
    l.still_as_the_host("after the host has opened a door");
    CHECK_EQ(l.made(0, d), 0);
    CHECK_EQ(l.made(1, d), 1);
    CHECK_EQ(l.made(2, d), 1);
    CHECK_EQ(l.at(1).world.props().counters().wishes, 0u);
}

TEST(World_GuestsDoorsDoNotCloseByThemselves) {
    Played l(1);
    const int d = l.free_door();
    l.host().level.press(d);
    REQUIRE(l.until([&] { return l.everybody_says(d, 1); }, 0.5));
    // The host stands still: his clock does too, and nobody else closes the door.
    for (int i = 0; i < 400; i++) {
        l.net.now += Party::kFrame;
        l.at(1).frame(Party::kFrame);
    }
    CHECK_EQ(l.at(1).says(d), 1u);
    l.run(2);
    l.still_as_the_host("after the pause");
    CHECK_EQ(l.at(1).says(d), 0u);
}

TEST(World_WishAgainstALock_IsRefusedAndTakenBack) {
    Played l;
    const int d = l.free_door();
    // Locked at the host in the same moment in which he presses the button.
    l.host().level.set(d, door::kLocked, 1);
    l.at(1).level.press(d);
    l.run(0.05);
    CHECK_EQ(l.at(1).says(d), 1u);
    CHECK(l.until([&] { return l.at(1).says(d) == 0 && l.at(1).says(d, door::kLocked) == 1; }, 0.5));
    l.still_as_the_host("after the refusal");
    CHECK_EQ(l.host().says(d), 0u);
    CHECK_EQ(l.made(0, d), 0);
    CHECK_EQ(l.made(2, d), 0);  // the third has never seen anything of it
    CHECK_EQ(l.at(1).world.props().counters().wishes_refused, 1u);
}

TEST(World_BothOpenTheSameDoor_ItOpensOnce) {
    Played l;
    const int d = l.heavy_door();
    l.at(1).level.press(d);
    l.at(2).level.press(d);
    l.still_as_the_host("after two wishes for the same");
    CHECK_EQ(l.host().says(d), 1u);
    CHECK_EQ(l.made(0, d), 1);
    CHECK_EQ(l.made(1, d), 0);
    CHECK_EQ(l.made(2, d), 0);
}

TEST(World_OpenAndCloseBeforeTheAnswer) {
    Played l(2, {.latency = 0.15});
    const int d = l.heavy_door();
    l.near(1, d).press(d);
    l.run(0.05);
    l.at(1).level.press(d);
    l.run(0.05);
    l.at(1).level.press(d);
    l.still_as_the_host("after three wishes in a row");
    CHECK_EQ(l.host().says(d), 1u);
    CHECK_EQ(l.made(1, d), 0);  // for him nothing has ever jumped back
    CHECK_EQ(l.made(0, d), 3);
}

TEST(World_CardOpensLockAndLaser_NobodyEchoes) {
    Played l;
    const int d = l.locked_door(), s = l.slot_of(d), laser = l.host().level.things[size_t(s)].laser;
    l.at(1).level.card(s);
    CHECK(l.until([&] { return l.everybody_says(s, 1) && l.everybody_says(d, 0, door::kLocked) && l.everybody_says(laser, 0); }, 0.5));
    l.still_as_the_host("after the card");
    CHECK_EQ(l.made(0, s), 1);
    CHECK_EQ(l.made(2, s), 1);
    // What the slot has brought about is nobody's wish: the third machine has asked for nothing.
    CHECK_EQ(l.at(1).world.props().counters().wishes, 3u);
    CHECK_EQ(l.at(2).world.props().counters().wishes, 0u);
}

TEST(World_LockedAgainInTheSameFrame) {
    // The others hear of the card only. With them it opens the lock as well, and nobody has wished for that.
    Played l;
    const int d = l.locked_door(), s = l.slot_of(d);
    l.near(0, s);
    l.host().level.card(s);
    l.host().level.set(d, door::kLocked, 1);
    l.still_as_the_host("after the card and the lock");
    CHECK_EQ(l.host().says(d, door::kLocked), 1u);
    CHECK_EQ(l.at(1).says(s), 1u);
    CHECK_EQ(l.at(1).world.props().counters().wishes + l.at(2).world.props().counters().wishes, 0u);
}

TEST(World_LockedAgainAfterTheCard_AlsoForALateJoiner) {
    Played l(1);
    const int d = l.locked_door(), s = l.slot_of(d);
    l.at(1).level.card(s);
    REQUIRE(l.calm());
    l.host().level.set(d, door::kLocked, 1);
    l.still_as_the_host("after it was locked again");
    CHECK_EQ(l.at(1).says(d, door::kLocked), 1u);
    l.join(2);
    REQUIRE(l.everybody_plays());
    l.still_as_the_host("after somebody has joined");
    CHECK_EQ(l.at(2).says(s), 1u);
    CHECK_EQ(l.at(2).says(d, door::kLocked), 1u);
    CHECK_EQ(l.at(2).world.props().counters().wishes, 0u);
}

TEST(World_MyDeedIsNotTakenForTheRegistrys) {
    // In every frame he breaks a lamp, and in every frame something else is changed for him. He is far away from
    // the lamps, so nobody would look at them in that very frame.
    Played l(1);
    const int d = l.heavy_door();
    const std::vector<int> lamps = l.host().level.all(Class::Breakable);
    REQUIRE(lamps.size() > 10);
    l.at(1).level.head_at = {500, 0, 500};
    l.run(0.3);
    size_t next = 0;
    l.at(1).on_late = [&] {
        if (next < lamps.size()) l.at(1).level.damage(lamps[next++]);
    };
    for (size_t i = 0; i < lamps.size() + 5; i++) {
        l.host().level.toggle(d);
        l.near_frame(0, d);
    }
    l.at(1).on_late = nullptr;
    l.still_as_the_host("after everything in the same frames");
    for (int lamp : lamps) CHECK_EQ(l.host().says(lamp), 1u);
}

TEST(World_WhatHappensWhileEnteringIsNobodysDeed) {
    // His coil plugs itself in after his level was looked at, but at the host somebody has taken it long ago.
    Played l(1);
    const int socket = l.host().level.all(Class::PlugSocket)[0];
    l.at(1).level.set(socket, 0, kNoItem);
    REQUIRE(l.calm());
    Machine& late = l.join(2);
    late.after_build = [&](MadeUp& level) { level.things[size_t(socket)].v[0] = kNoItem; };
    bool plugged = false;
    late.on_late = [&] {
        if (late.level.standing() && !plugged && late.registry->in_world()) {
            late.level.set(socket, 0, kFirstItem);
            plugged = true;
        }
    };
    REQUIRE(l.everybody_plays());
    late.on_late = nullptr;
    l.still_as_the_host("after the join");
    CHECK(plugged);
    CHECK_EQ(l.host().says(socket), kNoItem);
    CHECK_EQ(late.world.props().counters().wishes, 0u);
}

TEST(World_LateJoinerGetsEverythingAtOnceBeforeHePlays) {
    Played l(1);
    MadeUp& h = l.host().level;
    for (int i : h.all(Class::Breakable)) h.damage(i);
    for (int i : h.all(Class::FuseBox)) h.damage(i);
    for (int i : h.all(Class::CardSlot)) h.card(i);
    for (int i : h.all(Class::NaniteCube)) h.damage(i);
    h.press(l.heavy_door());
    REQUIRE(l.calm());
    Machine& late = l.join(2);
    REQUIRE(l.until([&] { return late.playing(); }));
    CHECK(late.level.applies > 30);
    CHECK_EQ(late.level.instant, late.level.applies);
    CHECK_EQ(late.says(l.heavy_door()), 1u);
    l.still_as_the_host("after the join");
    CHECK_EQ(late.level.instant, late.level.applies);
}

TEST(World_CubesTakeTheirNeighboursAlong_AtTheHostOnly) {
    Played l;
    const std::vector<int> cubes = l.host().level.all(Class::NaniteCube);
    REQUIRE(cubes.size() >= 8);
    const int first = cubes[0];
    l.at(1).level.damage(first);
    l.run(0.03);
    CHECK_EQ(l.at(1).says(first), 1u);
    CHECK_EQ(l.at(1).says(first + 1), 0u);
    l.still_as_the_host("after the chain");
    for (int i = first; i < first + 8; i++) CHECK_EQ(l.at(2).says(i), 1u);
    CHECK_EQ(l.at(1).world.props().counters().wishes, 1u);
}

TEST(World_NothingBrokenBecomesWhole) {
    Played l;
    const int lamp = l.host().level.all(Class::Breakable)[0];
    l.at(1).level.damage(lamp);
    l.at(2).level.damage(lamp);
    l.host().level.damage(lamp);
    l.still_as_the_host("after everybody has shot the same lamp");
    CHECK_EQ(l.made(0, lamp) + l.made(1, lamp) + l.made(2, lamp), 0);
}

TEST(World_ItemsInSockets_WaitForTheItem) {
    Played l;
    const int free_socket = l.first(Class::ChipSocket, [](const Thing& t) { return t.v[0] == kNoItem; });
    const u64 item = rep::make_entity_id(1, 77);
    l.at(2).level.arriving[item] = l.at(2).level.clock() + 1.0;
    l.host().level.items.insert(item);
    REQUIRE(l.at(1).level.put_chip(free_socket, item));
    l.run(0.5);
    CHECK_EQ(l.host().says(free_socket), item);
    CHECK_EQ(l.at(2).says(free_socket), kNoItem);
    l.still_as_the_host("after the item has been built");
    CHECK_EQ(l.at(2).says(free_socket), item);
}

TEST(World_ItemNotAtTheHostYet_IsDecidedAllTheSame) {
    Played l;
    const int free_socket = l.first(Class::ChipSocket, [](const Thing& t) { return t.v[0] == kNoItem; });
    const u64 item = rep::make_entity_id(1, 78);
    l.host().level.arriving[item] = l.host().level.clock() + 1.0;
    l.at(2).level.items.insert(item);
    REQUIRE(l.at(1).level.put_chip(free_socket, item));
    l.run(0.5);
    CHECK_EQ(l.at(2).says(free_socket), item);
    CHECK_EQ(l.host().says(free_socket), kNoItem);
    CHECK_EQ(l.at(1).says(free_socket), item);
    l.still_as_the_host("after the item has been built");
    CHECK_EQ(l.host().says(free_socket), item);
}

/// The host has pulled a plug and put it back so often that his last deeds were not passed on. Then somebody else puts in his own, and the
/// host does not have its object yet.
TEST(World_ItemsInSockets_AfterTheHostHasPlayedWithOne) {
    Played l;
    const int socket = l.host().level.all(Class::PlugSocket).front();
    const u64 item = rep::make_entity_id(1, 81);
    MadeUp& host = l.near(0, socket);
    for (int i = 0; i < 17; i++) {
        host.set(socket, plug_socket::kPlug, i % 2 ? kFirstItem : kNoItem);
        l.run(0.05);
    }
    CHECK(l.host().world.props().counters().hot > 0);
    host.arriving[item] = host.clock() + 1.0;
    for (int i : {1, 2}) l.at(i).level.items.insert(item);
    l.at(1).level.set(socket, plug_socket::kPlug, item);
    l.run(0.8);
    CHECK_EQ(l.at(1).says(socket), item);
    CHECK_EQ(l.at(2).says(socket), item);
    l.still_as_the_host("after the item has been built");
    CHECK(l.everybody_says(socket, item));
}

/// The items feature was switched off and on again, here or at the owner's: for some seconds the objects of what is his are gone here.
TEST(World_ItemsInSockets_AreMadeAnew) {
    Played l;
    const auto full = [](const Thing& t) { return t.v[0] != kNoItem; };
    const int chip = l.first(Class::ChipSocket, full), coil = l.first(Class::PlugSocket, full);
    for (const int who : {1, 0}) {
        l.at(who).level.lose(chip, 3);
        l.at(who).level.lose(coil, 6);
        l.run(2);
        for (const int i : {0, 1, 2}) {
            CHECK_EQ(l.at(i).says(chip), i == who ? kNoItem : kFirstItem);  // nobody has taken it out
            CHECK_EQ(l.at(i).says(coil), i == who ? kNoItem : kFirstItem);
        }
        l.run(5.5);
        CHECK(l.everybody_says(chip, kFirstItem));
        CHECK(l.everybody_says(coil, kFirstItem));
        l.still_as_the_host("after the objects have come back");
    }
    CHECK(l.everybody_says(chip, 0, chip_socket::kLocked));
    CHECK_EQ(l.host().level.siren.count, 0u);
    CHECK_EQ(l.at(1).world.props().counters().wishes, 0u);
}

/// Its owner has left meanwhile, or never switches the feature on again.
TEST(World_ItemsInSockets_DoNotComeBack) {
    Played l;
    const int socket = l.first(Class::ChipSocket, [](const Thing& t) { return t.v[0] == kNoItem; });
    const u64 item = rep::make_entity_id(1, 79);
    l.each([&](Machine& m) { m.level.items.insert(item); });
    REQUIRE(l.at(1).level.put_chip(socket, item));
    l.still_as_the_host("after he has put one in");
    CHECK(l.everybody_says(socket, item));
    l.leave(1);
    l.host().level.lose(socket, 1e9);
    l.at(2).level.lose(socket, 1e9);
    l.run(15);
    CHECK_EQ(l.host().world.props().thing(l.host().number(socket)).values[0].truth, item);  // it can still come back
    l.run(7);
    CHECK_EQ(l.host().world.props().thing(l.host().number(socket)).values[0].truth, kNoItem);
    l.still_as_the_host("after it was given up");
    // It is a socket like all others again.
    const u64 other = rep::make_entity_id(2, 80);
    l.each([&](Machine& m) { m.level.items.insert(other), m.level.things[size_t(socket)].away = 0; });
    REQUIRE(l.at(2).level.put_chip(socket, other));
    l.still_as_the_host("after another one was put in");
    CHECK(l.everybody_says(socket, other));
}

TEST(World_TakingAChip_LocksTheOthersEverywhere) {
    Played l;
    const int chip = l.host().level.all(Class::ChipSocket)[0];
    REQUIRE(l.at(1).level.take_chip(chip));
    l.still_as_the_host("after the chip");
    for (int i = chip; i < chip + 4; i++) CHECK_EQ(l.at(2).says(i, chip_socket::kLocked), 1u);
    CHECK_EQ(l.host().level.reinforcements, 1);
    CHECK_EQ(l.at(1).level.reinforcements + l.at(2).level.reinforcements, 0);
    // The game starts the alarm wherever a chip comes out of its socket. It counts once, for the thief.
    CHECK_EQ(l.host().level.siren.count, 1u);
    CHECK_EQ(l.at(1).level.blamed, 1);
    CHECK_EQ(l.host().level.blamed + l.at(2).level.blamed, 0);
}

TEST(World_FailuresAreTriedAgainWithPauses) {
    Played l(1);
    const int d = l.heavy_door();
    int left = 3;
    l.at(1).level.fails = [&](int) { return left-- > 0; };
    l.host().level.press(d);
    l.run(1);
    CHECK_EQ(l.at(1).says(d), 0u);
    CHECK(l.at(1).level.applies <= 2);
    l.still_as_the_host("after three failures");
    CHECK_EQ(l.at(1).says(d), 1u);
    CHECK_EQ(l.at(1).level.applies, 4);
}

TEST(World_WhatChangesAllTheTimeIsNotPassedOn) {
    Played l(1);
    const int d = l.heavy_door();
    l.near(0, d);
    const u64 before = l.host().registry->stats().operations;
    bool flicker = true;
    l.host().on_late = [&] {
        if (flicker) l.host().level.toggle(d);
    };
    l.run(10);
    CHECK(l.host().registry->stats().operations - before < 40);
    CHECK(l.host().world.props().counters().hot >= 1);
    flicker = false;
    l.still_as_the_host("after the flicker");
}

TEST(World_ValuesThatFightAreLeftAlone) {
    // Something on one machine undoes at once what the registry says.
    Played l(1);
    const int d = l.heavy_door();
    l.near(1, d);
    bool stubborn = true;
    l.at(1).on_late = [&] {
        if (stubborn) l.at(1).level.set(d, door::kOpen, 0);
    };
    l.host().level.press(d);
    l.run(12);
    CHECK(l.at(1).level.applies < 40);
    stubborn = false;
    l.still_as_the_host("after the fight");
}

TEST(World_AnswerThatNeverComes) {
    Played l(1);
    const int d = l.heavy_door();
    l.at(1).deaf = true;
    l.at(1).level.press(d);
    l.host().deaf = true;  // the wish is lost too
    l.run(4);
    CHECK_EQ(l.at(1).says(d), 1u);
    CHECK(l.until([&] { return l.at(1).says(d) == 0; }, 3));
    CHECK_EQ(l.at(1).world.props().counters().impatient, 1u);
}

TEST(World_NobodyIsImpatientWithAHostWhoIsAway) {
    Played l(1);
    const int d = l.heavy_door();
    l.net.outage(1, 20);
    l.at(1).level.press(d);
    l.run(19);
    CHECK_EQ(l.at(1).says(d), 1u);
    l.still_as_the_host("after the silence");
    CHECK_EQ(l.at(1).says(d), 1u);
    CHECK_EQ(l.at(1).world.props().counters().impatient, 0u);
    CHECK_EQ(l.made(1, d), 0);
}

TEST(World_WishesLostInARepairAreMadeAgain) {
    Played l(1);
    const int d = l.heavy_door();
    l.host().deaf = true;
    l.at(1).level.press(d);
    l.run(0.3);
    REQUIRE(l.host().missed == 1);
    l.host().deaf = false;
    l.at(1).world.resynced();
    l.still_as_the_host("after the repair");
    CHECK_EQ(l.host().says(d), 1u);
    CHECK_EQ(l.made(1, d), 0);
}

TEST(World_ProposeDoesItHereAndEverywhere) {
    Played l;
    const int d = l.heavy_door();
    const Key key = l.at(1).world.key_of(l.at(1).number(d));
    REQUIRE(key != 0);
    CHECK_EQ(key, l.host().world.key_of(l.host().number(d)));
    CHECK(l.at(1).world.propose(key, 1, door::kOpen));
    CHECK_EQ(l.at(1).says(d), 1u);
    CHECK(!l.at(1).world.propose(key, 7, door::kOpen));
    CHECK(!l.at(1).world.propose(key + 1, 1, door::kOpen));
    l.still_as_the_host("after a proposal");
    CHECK_EQ(l.at(2).says(d), 1u);
}

TEST(World_SessionEnds_EverythingBelongsToTheGameAgain) {
    Played l(1);
    Machine& guest = l.at(1);
    int still = 0;
    for (const Thing& t : guest.level.things) still += t.still;
    CHECK(still > 10);
    guest.world.session_ended();
    for (const Thing& t : guest.level.things) {
        CHECK(!t.still);
        CHECK(!t.driven);
        CHECK(t.found.cls != Class::Crate || !t.there);
    }
    CHECK(guest.world.ready());
    CHECK(guest.world.level_ready());
    CHECK(guest.level.problems.empty());
}

TEST(World_HostingStartsInTheMiddleOfALevel) {
    Warnings warnings;
    Party p(3);
    Machine& h = p.host();
    // Played alone for a while: the level was surveyed when it stood, and things have changed since.
    h.world.session_ended();
    h.go_to(11);
    REQUIRE(p.until([&] { return h.level.standing() && h.world.ready(); }));
    for (int i : h.level.all(Class::NaniteCube)) h.level.damage(i);
    h.level.press(h.level.all(Class::Door)[0]);
    p.run(2);
    CHECK(h.world.ready());
    CHECK_EQ(int(h.world.level()), int(Level::Same));
    h.world.session_started(*h.registry);
    CHECK(!h.world.ready());
    p.join(1);
    REQUIRE(p.everybody_plays());
    REQUIRE(p.calm());
    p.compare("after joining a game that was played alone");
    CHECK_EQ(int(p.at(1).world.level()), int(Level::Same));
}
