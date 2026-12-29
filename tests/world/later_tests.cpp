// What the plain loop does not show: merchants, values of one machine only, who gets the blame, parts of items.
#include "game/world/feed.hpp"
#include "party.hpp"

using namespace world_test;

TEST(World_MerchantIsFreeEverywhere_WhoeverHasTalkedToHim) {
    Played l;
    const int m = l.host().level.all(Class::Merchant)[0];
    l.at(1).level.set(m, merchant::kFree, 1);  // a conversation on his machine
    l.still_as_the_host("after the conversation");
    CHECK_EQ(l.host().says(m), 1u);
    CHECK_EQ(l.at(2).says(m), 1u);
    l.join(3);
    REQUIRE(l.everybody_plays());
    CHECK_EQ(l.at(3).says(m), 1u);
}

/// Each game writes it into its own save, and its quests hear of it: for each of them it is a deed of his own. What else others do is not.
TEST(World_MerchantIsFree_AndEverybodyCountsIt) {
    for (const int who : {0, 1}) {
        Played l;
        const int m = l.host().level.all(Class::Merchant)[0], lamp = l.host().level.all(Class::Breakable)[0];
        l.at(who).level.set(m, merchant::kFree, 1);
        l.at(who).level.damage(lamp);
        l.still_as_the_host("after he was freed");
        for (int i = 0; i < 3; i++) CHECK_MSG(l.at(i).level.credited == (i == who ? std::vector<int>{} : std::vector<int>{m}), "freed by %d, on machine %d: %d changes count for its player", who, i, int(l.at(i).level.credited.size()));
        l.join(3);
        REQUIRE(l.everybody_plays());
        CHECK(l.at(3).level.credited == std::vector<int>{m});
    }
}

TEST(World_LockOfAOneWayDoorIsEachMachinesOwn) {
    // Every machine writes that lock by itself, depending on where its own player stands.
    Warnings warnings;
    Party p(5);
    const auto one_way = [](MadeUp& level) {
        for (int d : level.all(Class::Door))
            if (level.things[size_t(d)].close_after == 0) {
                level.things[size_t(d)].found.private_values = 1 << door::kLocked;
                break;
            }
    };
    p.host().after_build = one_way;
    p.host().go_to(5);
    p.join(1).after_build = one_way;
    p.join(2).after_build = one_way;
    REQUIRE(p.everybody_plays());
    int d = -1;
    for (int i : p.host().level.all(Class::Door))
        if (p.host().level.things[size_t(i)].found.private_values) d = i;
    REQUIRE(d >= 0);
    p.at(1).on_late = [&] { p.at(1).level.set(d, door::kLocked, 1); };
    p.at(2).on_late = [&] { p.at(2).level.set(d, door::kLocked, 0); };
    p.run(2);
    CHECK_EQ(p.at(1).says(d, door::kLocked), 1u);
    CHECK_EQ(p.at(2).says(d, door::kLocked), 0u);
    CHECK_EQ(p.at(1).world.props().counters().wishes, 0u);
    // It opens for everybody all the same, also where it is locked for the player.
    p.host().level.set(d, door::kLocked, 1);
    p.at(2).level.press(d);
    CHECK(p.until([&] { return p.host().says(d) == 1 && p.at(1).says(d) == 1; }, 1));
}

TEST(World_TheHostKnowsForWhomHeDoesSomething) {
    Played l;
    const int box = l.host().level.all(Class::FuseBox)[0];
    l.at(2).level.damage(box);
    l.still_as_the_host("after the fuse");
    CHECK_EQ(l.host().level.for_others[2], 1);
    CHECK_EQ(l.host().level.for_others.size(), size_t(1));
}

TEST(World_AlarmCountsForWhoHasTrippedIt) {
    Played l;
    l.at(1).level.trip_alarm(true, {1, 1, 1});
    l.run(0.5);
    CHECK_EQ(l.at(1).level.blamed, 1);
    CHECK_EQ(l.at(2).level.blamed, 0);
    CHECK_EQ(l.host().level.blamed, 0);
    // Within five seconds the game does not take another one, and nobody is blamed for it.
    l.at(2).level.trip_alarm(true, {2, 2, 2});
    l.run(1);
    CHECK_EQ(l.at(2).level.blamed, 0);
    CHECK_EQ(l.host().level.siren.count, 1u);
    l.run(5);
    l.host().level.trip_alarm(true, {3, 3, 3});
    l.run(0.5);
    CHECK_EQ(l.host().level.blamed, 1);
    CHECK_EQ(l.at(1).level.blamed, 1);
    CHECK_EQ(l.at(2).level.blamed, 0);
    CHECK_EQ(l.at(2).level.siren.count, 2u);
}

namespace {
/// A spinner that player 1 has put there, with its object everywhere.
rep::EntityId spinner(Played& l, bool at_the_host = true) {
    const rep::EntityId item = l.at(1).registry->spawn(coop::game::kItem, {});
    l.at(1).item_built(item, 4);
    REQUIRE(l.until([&] { return l.host().registry->find(item) && l.at(2).registry->find(item); }, 1));
    if (at_the_host) l.host().item_built(item, 4);
    l.at(2).item_built(item, 4);
    return item;
}
u64 plate(Machine& m, rep::EntityId item, int n) { return m.level.parts.at(item)[size_t(n)].v[0]; }
size_t props(Machine& m) {
    size_t n = 0;
    m.registry->each(coop::game::kProp, [&](rep::Entity&) { n++; });
    return n;
}
}  // namespace

TEST(World_PartsOfItems_BreakForAll) {
    Played l;
    const rep::EntityId item = spinner(l);
    l.at(2).level.parts[item][2].v[0] = 1;  // his bullet
    CHECK(l.until([&] { return plate(l.host(), item, 2) == 1 && plate(l.at(1), item, 2) == 1; }, 1));
    CHECK_EQ(plate(l.at(1), item, 1), 0u);
    l.still_as_the_host("after a plate is broken");
}

TEST(World_PartsOfItems_WhenTheObjectIsMadeAnew) {
    Played l;
    const rep::EntityId item = spinner(l);
    l.at(1).level.parts[item][0].v[0] = 1;
    REQUIRE(l.until([&] { return plate(l.host(), item, 0) == 1 && plate(l.at(2), item, 0) == 1; }, 1));
    // The new object is whole again. It must be broken before anybody sees it, at the host too.
    l.at(2).item_built(item, 4);
    l.host().item_built(item, 4);
    const int instant = l.at(2).level.instant;
    l.frame();
    CHECK_EQ(plate(l.at(2), item, 0), 1u);
    CHECK_EQ(plate(l.host(), item, 0), 1u);
    CHECK_EQ(l.at(2).level.instant, instant + 1);
    CHECK_EQ(plate(l.at(2), item, 1), 0u);
    l.still_as_the_host("after both objects were made anew");
}

TEST(World_PartsOfItems_HitBeforeTheHostHasTheObject) {
    Played l;
    const rep::EntityId item = spinner(l, false);
    l.at(1).level.parts[item][3].v[0] = 1;
    l.run(1);
    CHECK_EQ(plate(l.at(2), item, 3), 0u);
    l.host().item_built(item, 4);
    CHECK(l.until([&] { return plate(l.host(), item, 3) == 1 && plate(l.at(2), item, 3) == 1; }, 1));
    CHECK_EQ(plate(l.at(1), item, 3), 1u);
    l.still_as_the_host("after the host has caught up");
    CHECK_EQ(Warnings::with("not here"), 0);
}

TEST(World_PartsOfItems_BrokenBeforeAnybodyHeardOfIt) {
    // The host has played with it alone, or while this feature was off. A new object of it is whole, everywhere else.
    Played l(1);
    const rep::EntityId item = l.host().registry->spawn(coop::game::kItem, {});
    l.host().item_built(item, 4, {0, 2});
    l.host().item_built(item + 1000, 4, {1}, Class::PopTarget);  // of something that is not in the registry: nobody's business
    REQUIRE(l.until([&] { return l.at(1).registry->find(item) != nullptr; }, 1));
    l.at(1).item_built(item, 4);
    CHECK(l.until([&] { return plate(l.at(1), item, 0) == 1 && plate(l.at(1), item, 2) == 1; }, 1));
    CHECK_EQ(plate(l.at(1), item, 1), 0u);
    l.join(2);
    REQUIRE(l.everybody_plays());
    l.at(2).item_built(item, 4);
    CHECK(l.until([&] { return plate(l.at(2), item, 0) == 1 && plate(l.at(2), item, 2) == 1; }, 1));
    // A guest's own: he has broken a plate of it while this feature was off at his place.
    const rep::EntityId his = l.at(1).registry->spawn(coop::game::kItem, {});
    l.at(1).item_built(his, 4, {3});
    REQUIRE(l.until([&] { return l.host().registry->find(his) && l.at(2).registry->find(his); }, 1));
    l.host().item_built(his, 4);
    l.at(2).item_built(his, 4);
    CHECK(l.until([&] { return plate(l.host(), his, 3) == 1 && plate(l.at(2), his, 3) == 1; }, 2));
    l.still_as_the_host("after all of them have come");
}

TEST(World_PartsOfItems_FallenBeforeAnybodyHeardOfIt) {
    Played l(1);
    const rep::EntityId item = l.host().registry->spawn(coop::game::kItem, {});
    l.host().item_built(item, 3, {1}, Class::PopTarget);
    REQUIRE(l.until([&] { return l.at(1).registry->find(item) != nullptr; }, 1));
    l.at(1).item_built(item, 3, {}, Class::PopTarget);
    CHECK(l.until([&] { return plate(l.at(1), item, 1) == 1; }, 1));
    // It can stand up again. What a guest's says, that nobody knows of, does not count.
    l.at(1).level.parts[item][1].v[0] = 0;
    CHECK(l.until([&] { return plate(l.host(), item, 1) == 0; }, 1));
    l.at(1).item_built(item, 3, {2}, Class::PopTarget);
    l.run(1);
    CHECK_EQ(plate(l.at(1), item, 2), 0u);
    CHECK_EQ(plate(l.host(), item, 2), 0u);
    l.still_as_the_host("after all of it");
}

TEST(World_PartsOfItems_EndWithTheItem) {
    Played l;
    const size_t before = props(l.host());
    const rep::EntityId item = spinner(l);
    l.at(1).level.parts[item][0].v[0] = l.at(1).level.parts[item][1].v[0] = 1;
    l.run(0.5);
    CHECK_EQ(props(l.at(2)), before + 2);
    l.at(1).registry->despawn(item);
    l.at(1).item_gone(item);
    l.run(0.1);
    l.host().item_gone(item);
    l.at(2).item_gone(item);
    l.still_as_the_host("after the item has ended");
    CHECK_EQ(props(l.host()), before);
    CHECK_EQ(props(l.at(2)), before);
    // The numbers are used again for the next one.
    const int size = l.host().world.props().size();
    spinner(l);
    CHECK_EQ(l.host().world.props().size(), size);
}

TEST(World_PastTheAirlock) {
    Played l(1);
    Machine& m = l.at(1);
    const int gate = m.level.all(Class::Airlock)[0], front = m.level.things[size_t(gate)].front;
    m.level.head_at = m.level.things[size_t(gate)].found.at;
    l.run(0.1);
    CHECK(!m.world.past_airlock());
    REQUIRE(m.level.press_airlock(gate));
    l.run(0.3);
    m.level.walk_into(gate);
    l.run(2.5);
    CHECK(!m.world.past_airlock());
    m.level.walk_out();
    l.run(0.1);
    CHECK(m.world.past_airlock());
    // Back again, and out by the front door.
    m.level.walk_into(gate);
    l.run(0.5);
    m.level.things[size_t(front)].v[0] = 1;
    m.level.things[size_t(front) + 1].v[0] = 0;
    m.level.things[size_t(gate)].no_check_until = 1e9;
    l.run(0.1);
    m.level.walk_out();
    l.run(0.1);
    CHECK(!m.world.past_airlock());
    // Through it once more; then he dies and comes out of his tube.
    m.level.things[size_t(gate)].no_check_until = 0;
    m.level.walk_into(gate);
    l.run(3);
    m.level.walk_out();
    l.run(0.1);
    CHECK(m.world.past_airlock());
    m.level.head_at += {0, 0, 40};
    l.run(0.1);
    CHECK(!m.world.past_airlock());
}

TEST(World_TurretsGetAnEntityWhenAnotherFeatureWantsOne) {
    Played l;
    const int lamp = l.host().level.all(Class::Breakable)[0];
    const Key key = l.host().world.key_of(l.host().number(lamp));
    CHECK_EQ(l.at(1).world.entity_for(key), rep::kNoEntity);
    const rep::EntityId id = l.host().world.entity_for(key);
    REQUIRE(id != rep::kNoEntity);
    CHECK_EQ(l.host().world.entity_for(key), id);
    CHECK_EQ(l.host().world.entity_for(key + 1), rep::kNoEntity);
    CHECK(l.until([&] { return l.at(1).world.entity_of(l.at(1).number(lamp)) == id; }, 1));
    l.at(1).level.damage(lamp);
    l.still_as_the_host("after it has got a value too");
}

TEST(World_ThingFallsOnAButton_ItIsPressedOnce) {
    // Player 1 has thrown it. The others see it fall on the same button a moment later, when the flap that
    // the button moves is open for them already. The button is a toggle.
    Played l(3, {.latency = 0.05});
    const int flap = l.host().level.all(Class::CoilPort)[0];
    for (int round = 1; round <= 4; round++) {
        for (int m : {1, 0, 2, 3}) {
            const Whose thing = m == 1 ? Whose::Mine : Whose::Others;
            if (may_press({&thing, 1})) l.at(m).level.toggle(flap);
            l.run(0.12);
            for (int k = 0; k < 4; k++) CHECK_EQ(l.at(k).says(flap), u64(round % 2));
        }
        l.still_as_the_host("after the thing has fallen");
    }
}
