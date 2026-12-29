// One situation each, on a calm network unless it says otherwise. After each of them everything must be in order for
// everybody.
#include <algorithm>
#include <chrono>

#include "game.hpp"

namespace coop::items {

TEST(Scene_EverybodySeesWhatLiesThere) {
    Game g(3, {.loose = 12, .keyed = 3, .enemies = 2});
    size_t items = 0;
    g.host().registry->each(game::kItem, [&](rep::Entity&) { items++; });
    CHECK_EQ(items, size_t(12 + 3 + 2 + 2 * 2));  // and what the two guests have in hand and holster
}

TEST(Scene_KeyedThingsAreNotMadeAnew) {
    Game g(2, {.loose = 0, .keyed = 3, .enemies = 0});
    CHECK_EQ(g.world(1).builds, 0);
    int bound = 0;
    for (auto& [id, o] : g.world(1).objects()) bound += o->key != 0 && o->stand == Object::Stand::Rails;
    CHECK_EQ(bound, 3);
}

TEST(Scene_LateGuestGetsWhatHasChanged) {
    Game g(2, {.keyed = 2});
    // A thing with a key that is not any more what it was, and one that is gone.
    std::vector<Soul> keyed;
    for (auto& [key, s] : g.key_souls) keyed.push_back(s);
    REQUIRE(g.grab(1, keyed[0]));
    g.step(0.5);
    g.world(1).use_up(g.thing(1, keyed[0]), "used up");
    g.order("one is used up");
    g.join(2);
    REQUIRE(g.until(10, [&] { return g.everybody_in(); }));
    g.order("a third one has come");
    CHECK_EQ(g.thing(2, keyed[0]), Thing(0));
}

TEST(Scene_WhatHeHasTakenBeforeHeJoins) {
    // Ben is in his own hub, takes the horseshoe that lies there from the start, puts a rifle that is shown there on his shoulder and
    // something else into a bag. Then he joins the others. He has it on him like all that he brings, also when their hub has the
    // same two things in the same places. What he leaves lying is collected by his hub, as if he went somewhere alone.
    for (const bool hub : {true, false}) {
        Game g(2, {.hub = hub, .loose = 0, .keyed = 2, .enemies = 0});
        Soul horseshoe = 0, rifle = 0, stays = 0, in_the_bag = 0;
        g.join(2, [&](World& w) {
            const auto placed = [&](u16 def, u64 key) {
                Object& o = w.make(def, {0.5f, 1, 0}, Origin::World, key, g.ledger.create("of his own scene"));
                o.moves_until = 0;
                return std::pair{o.id, o.soul};
            };
            const auto a = placed(kJunk, g.key(0)), b = placed(kGun, g.key(1)), c = placed(kJunk, 77), d = placed(kSight, 0), bag = placed(kBag, 78);
            horseshoe = a.second, rifle = b.second, stays = c.second, in_the_bag = d.second;
            REQUIRE(w.grab(1, b.first) && w.store(1, 2));
            REQUIRE(w.grab(1, d.first) && w.put_in_bag(1, bag.first));
            REQUIRE(w.grab(1, bag.first) && w.put_in_stash(1));
            REQUIRE(w.grab(1, a.first));
        });
        REQUIRE(g.until(10, [&] { return g.everybody_in(); }));
        g.order("he has come");
        for (Soul s : {horseshoe, rifle}) {
            const Object* o = g.world(2).find_soul(s);
            CHECK_MSG(o && o->stand == Object::Stand::Live && int(g.owner(s)) == 2, "%s: %s", s == rifle ? "the rifle" : "the horseshoe", o ? "not his" : "he has lost it");
        }
        CHECK_MSG(g.world(2).find_soul(in_the_bag), "what is in his bag is gone");
        CHECK_EQ(g.world(2).find_soul(stays) != nullptr, hub);
        // Hers are there as well, once.
        for (int i = 0; i < 2; i++) CHECK(g.world(2).find_soul(g.key_souls.at(g.key(i))));
    }
}

TEST(Take_FromTheGround) {
    Game g(3);
    const Soul s = g.lying(0, kMagazine);
    const int builds = g.world(2).builds;
    REQUIRE(g.grab(1, s));
    g.one();
    CHECK(g.world(1).find_soul(s)->stand == Object::Stand::Live);  // in the same frame, nothing waits
    g.order("anna has it");
    CHECK(g.holds(1, s));
    CHECK_EQ(int(g.owner(s)), 1);
    g.world(1).release(0);
    g.order("anna has put it down");
    CHECK_EQ(g.world(2).builds, builds);  // nothing has changed about it: it is the same object as before
}

TEST(Take_TwoAtOnce) {
    Game g(3);
    for (int round = 0; round < 4; round++) {
        const Soul s = g.lying(round % 3, kGun);
        REQUIRE(g.grab(1, s) && g.grab(2, s));
        if (round == 3) REQUIRE(g.grab(0, s));
        g.order("two have grabbed the same gun");
        CHECK_EQ(int(g.holds(0, s)) + int(g.holds(1, s)) + int(g.holds(2, s)), 1);
        for (int m = 0; m < 3; m++) g.world(m).release(0);
        g.order("and let go");
    }
}

TEST(Take_WhatIsChangedArrivesChanged) {
    Game g(3);
    const Soul s = g.lying(0, kMagazine);
    const size_t before = g.rounds(0, s);
    REQUIRE(g.grab(1, s));
    g.step(0.5);
    REQUIRE(g.world(1).fire(0));
    g.world(1).release(0, true);
    // Nobody sees it as it was, not even for a moment: that it lies there and what has become of it is told together.
    REQUIRE(g.until(2, [&] {
        const Object* o = g.world(2).find_soul(s);
        return o && o->stand == Object::Stand::Rails;
    }));
    CHECK_EQ(g.rounds(2, s), before - 1);
    g.order("thrown with a round less");
    CHECK_EQ(g.rounds(0, s), before - 1);
    CHECK_EQ(g.rounds(2, s), before - 1);
}

TEST(Take_OutOfAFriendsHand) {
    Game g(3);
    const Soul s = g.lying(1, kGun);
    REQUIRE(g.grab(1, s));
    g.order("anna holds it");
    REQUIRE(g.reach(2, s, 1));
    g.order("ben has gripped it");
    CHECK(g.holds(2, s) && !g.holds(1, s));
    // Nobody waits for ever: ben lets go before the answer.
    REQUIRE(g.reach(1, s));
    g.one();
    g.world(1).release(0);
    // Not even for the moment in which an open hand lets it fall.
    for (int i = 0; i < 40; i++) {
        g.one();
        CHECK(!g.holds(1, s));
    }
    g.order("anna has reached for it and changed her mind");
    CHECK(!g.holds(1, s) && !g.holds(2, s));
    CHECK(g.place(s).kind == Place::Kind::Free);
}

/// One way through the network: in one house, between two towns, across a continent.
constexpr double kWays[] = {0.0025, 0.02, 0.05};

TEST(Take_WithBothHandsAndTwice) {
    // The second hand comes a moment after the first, or he presses the button once more. Both times he asks, and when his second question
    // gets to whom the gun belongs, that is he himself. A gun is in both hands then; a magazine the second hand takes out of the first.
    enum class How { BothHands, Twice };
    for (const double way : kWays)
        for (const int taker : {1, 0})
            for (const auto& [how, def, in] : {std::tuple{How::BothHands, kGun, 3}, {How::BothHands, kMagazine, 2}, {How::Twice, kGun, 1}})
                for (const int later : {0, 1, 2, 3, 5, 7, 10}) {
                    Game g(2, {.way = {.latency = way}});
                    const Soul thing = g.lying(1 - taker, def);
                    REQUIRE(g.grab(1 - taker, thing));
                    g.order("one of them holds it");
                    REQUIRE(g.reach(taker, thing, 0));
                    for (int i = 0; i < later; i++) g.one();
                    if (how == How::Twice) g.world(taker).release(0), g.one();
                    const int hand = how == How::Twice ? 0 : 1;
                    if (!g.reach(taker, thing, hand)) g.grab(taker, thing, hand);
                    g.order("the other one has gripped it");
                    static const char* const kWhere[] = {"nobody has it", "it is in the left hand", "it is in the right hand", "it is in both hands"};
                    CHECK_MSG(g.hands(taker, thing) == in && !g.holds(1 - taker, thing), "%s, a %s, %.1f ms, %s %d frames later: %s", taker ? "anna" : "the host", def == kGun ? "gun" : "magazine",
                              way * 1e3, how == How::Twice ? "once more" : "the other hand", later, g.holds(1 - taker, thing) ? "he has it still" : kWhere[g.hands(taker, thing)]);
                }
}

TEST(Take_TwoAtOnceOutOfAThirdOnesHand) {
    for (const double way : kWays)
        for (int later = 0; later < 14; later++) {
            Game g(3, {.way = {.latency = way}});
            const Soul gun = g.lying(1, kGun);
            REQUIRE(g.grab(1, gun));
            g.order("anna holds it");
            REQUIRE(g.reach(later % 2 ? 0 : 2, gun));
            for (int i = 0; i < later; i++) g.one();
            const int second = later % 2 ? 2 : 0;
            if (!g.reach(second, gun)) g.grab(second, gun);
            g.order("two have gripped it");
            CHECK_MSG(g.holds(0, gun) + g.holds(1, gun) + g.holds(2, gun) == 1, "%.1f ms, %d frames later: it is in %d hands", way * 1e3, later, g.holds(0, gun) + g.holds(1, gun) + g.holds(2, gun));
        }
}

TEST(Take_WhileTheOtherOneLetsGo) {
    // He closes his hand around it, keeps it closed, and the other one opens his at about the same time. It is in his hand, also when it
    // brushes against the hand of the one who has let go of it on its way.
    for (const double way : {0.0025, 0.01, 0.02, 0.05, 0.1})
        for (const int taker : {1, 0})
            for (const bool brushes : {false, true})
                for (int lets_go = -6; lets_go <= 7; lets_go++) {
                    const int giver = 1 - taker;
                    Game g(2, {.way = {.latency = way}});
                    const Soul gun = g.lying(giver, kGun);
                    REQUIRE(g.grab(giver, gun));
                    g.order("one of them holds it");
                    bool gripped = false;
                    for (int i = -6; i < 20; i++) {
                        if (i == 0) gripped = g.reach(taker, gun) || g.grab(taker, gun);
                        if (i == lets_go && g.holds(giver, gun)) g.world(giver).release(0);
                        if (brushes && i > lets_go && i < lets_go + 12) g.at(giver).core->wake(g.thing(giver, gun));
                        g.one();
                    }
                    REQUIRE(gripped);
                    g.order("the other one has gripped it");
                    CHECK_MSG(g.holds(taker, gun), "%.1f ms, %s lets go %d frames after the other one has gripped it%s: it falls", way * 1e3, giver ? "anna" : "the host", lets_go,
                              brushes ? ", and it brushes against his hand" : "");
                }
}

TEST(Take_WithOneHandWhileTheOtherPullsARoundOut) {
    // Her left hand is closed around the magazine in his when he lets go of it, and her right one pulls a round out of it as soon as it stands
    // there. She keeps what she has pulled out, and that round is there once.
    int tried = 0, kept = 0;
    for (const double way : {0.02, 0.05})
        for (int at = 0; at < 16; at++) {
            Game g(2, {.way = {.latency = way}});
            World& anna = g.world(1);
            const Soul magazine = g.lying(0, kMagazine);
            while (g.rounds(0, magazine) < 3) g.world(0).find_soul(magazine)->rounds.push_back(g.ledger.create("one more in it"));
            REQUIRE(g.grab(0, magazine));
            g.order("the host holds it");
            REQUIRE(g.reach(1, magazine));
            g.world(0).release(0);
            for (int i = 0; i < at; i++) g.one();
            const Object* here = anna.find_soul(magazine);
            const bool pulled = here && here->stand == Object::Stand::Rails && anna.pull(1, here->id);
            g.order("each round is there once");
            tried += pulled, kept += pulled && anna.holds(1) && g.rounds(1, magazine) == 2;
        }
    CHECK_MSG(tried > 0 && kept == tried, "she has pulled one out %d times, and kept it %d times", tried, kept);
}

TEST(Take_ToAndFroAgainAndAgain) {
    // A safety in the grip of a pistol springs back when a hand lets go of it. So the copy of whoever has lost it is another one than is
    // written down, every time, and is thrown away. However often that happens: who grips it has it as soon as it is his.
    Game g(2, {.way = {.latency = 0.02}});
    const Soul pistol = g.lying(0, kGun);
    REQUIRE(g.grab(0, pistol));
    g.order("the host holds it");
    for (int i = 0; i < 16; i++) {
        const int from = i % 2, to = 1 - from;
        REQUIRE(g.reach(to, pistol));
        const double since = g.now;
        REQUIRE_MSG(g.until(4, [&] { return g.holds(to, pistol) || !g.world(to).gripping[0]; }) && g.holds(to, pistol), "the %dth time his hand opens after %.1f s", i + 1, g.now - since);
        CHECK_MSG(g.now - since < 0.15, "the %dth time it takes %.2f s", i + 1, g.now - since);
        g.step(0.1);
        Object* his = g.world(from).find_soul(pistol);
        if (his && his->stand != Object::Stand::Live) his->laser = !his->laser;
        g.step(1.1);
    }
}

TEST(Take_OutOfAFriendsHandWithWhatHeHasDone) {
    Game g(2);
    const Soul s = g.lying(1, kMagazine);
    const size_t before = g.rounds(1, s);
    REQUIRE(g.grab(1, s));
    g.order("anna holds it");
    // The first one is written down, the second one has to wait: something in a hand is not written down all the time.
    REQUIRE(g.world(1).fire(0));
    g.step(0.5);
    REQUIRE(g.world(1).fire(0));
    g.one();
    REQUIRE(g.reach(0, s));
    g.order("the host has it");
    CHECK(g.holds(0, s));
    CHECK_EQ(g.rounds(0, s), before - 2);
}

TEST(Take_OutOfAFriendsHolster) {
    Game g(3);
    const Soul s = g.lying(1, kGun);
    REQUIRE(g.grab(1, s));
    g.step(0.3);
    REQUIRE(g.world(1).store(0, 2));
    g.order("in anna's holster");
    CHECK(g.place(s).kind == Place::Kind::Slot);
    REQUIRE(g.reach(2, s) && g.world(1).draw(0, 2));
    g.order("she draws in the same moment");
    CHECK_EQ(int(g.holds(1, s)) + int(g.holds(2, s)), 1);
    const int who = g.holds(1, s) ? 1 : 2;
    REQUIRE(g.world(who).store(0, 0));
    g.order("in a holster again");
    REQUIRE(g.reach(0, s));
    g.order("the host has taken it");
    CHECK(g.holds(0, s));
}

TEST(Take_ACopyOutOfALockedHolster) {
    Game g(2);
    const Soul s = g.lying(1, kMagazine);
    REQUIRE(g.grab(1, s));
    g.step(0.3);
    REQUIRE(g.world(1).store(0, 2));
    g.world(1).copies[2] = true;
    g.order("locked");
    REQUIRE(g.reach(0, s));
    g.order("the host has a copy");
    REQUIRE(g.world(0).holds(0));
    CHECK(g.world(0).find(g.world(0).in_hand(0).front())->soul != s);
    CHECK(g.place(s).kind == Place::Kind::Slot);
}

TEST(Take_FromAnEnemy) {
    Game g(2, {.enemies = 1});
    Soul s = 0;
    for (auto& [id, o] : g.world(0).objects())
        if (o->enemy) s = o->soul;
    REQUIRE(s && g.place(s).kind == Place::Kind::EnemyHand);
    REQUIRE(g.reach(1, s));
    g.order("anna has taken the enemy's gun");
    CHECK(g.holds(1, s));
}

namespace {
/// What an enemy has in his hand, on the host's machine.
Soul of_an_enemy(Game& g) {
    for (auto& [id, o] : g.world(0).objects())
        if (o->enemy) return o->soul;
    return 0;
}
}  // namespace

TEST(Take_AnEnemyKeepsWhatIsOnlyTouched) {
    // The host closes his hand around an enemy's gun and lets go without having torn it away. The enemy has it still, and when a guest takes
    // it later his hand is empty.
    Game g(2, {.enemies = 1});
    const Soul gun = of_an_enemy(g);
    REQUIRE(gun && g.world(0).grab(0, g.thing(0, gun), false));
    g.step(0.3);
    g.world(0).release(0);
    g.order("the host has let go of it");
    CHECK(g.world(0).find_soul(gun)->enemy != 0);
    CHECK_MSG(g.place(gun).kind == Place::Kind::EnemyHand, "for everybody it is at %d", int(g.place(gun).kind));
    REQUIRE(g.reach(1, gun));
    g.order("anna has taken it");
    CHECK(g.holds(1, gun) && !g.world(0).find_soul(gun)->enemy);
}

TEST(Take_TwoAtOnceFromAnEnemy) {
    // The host has his hand on it, and has not torn it away yet, when a guest gets it: or the other way round.
    for (const double way : kWays)
        for (int later = -6; later <= 6; later++)
            for (const bool tears : {false, true}) {
                Game g(2, {.way = {.latency = way}, .enemies = 1});
                const Soul gun = of_an_enemy(g);
                for (int i = -6; i < 7; i++) {
                    if (i == 0) g.reach(1, gun);
                    if (i == later) g.world(0).grab(0, g.thing(0, gun), tears);
                    g.one();
                }
                g.order("two have gripped it");
                const bool enemys = g.world(0).find_soul(gun)->enemy != 0;
                CHECK_MSG(g.holds(0, gun) + g.holds(1, gun) == 1 && !(enemys && g.holds(1, gun)), "%.1f ms, %d frames later: the host has it %d, anna %d, the enemy %d", way * 1e3, later, g.holds(0, gun), g.holds(1, gun), enemys);
            }
}

TEST(Take_WhatFlies) {
    Game g(2);
    const Soul s = g.lying(0, kJunk);
    REQUIRE(g.grab(0, s));
    g.step(0.3);
    g.world(0).release(0, true);
    g.step(0.35);
    REQUIRE(g.grab(1, s));
    g.order("caught");
    CHECK(g.holds(1, s));
}

TEST(Groups_MagazineAndSight) {
    Game g(3);
    const Soul gun = g.lying(0, kGun), magazine = g.lying(1, kMagazine), sight = g.lying(2, kSight);
    REQUIRE(g.grab(1, gun, 1) && g.grab(1, magazine, 0));
    g.step(0.4);
    REQUIRE(g.world(1).join(0, g.thing(1, gun)));
    g.step(0.4);
    CHECK(g.place(magazine).kind == Place::Kind::Part);
    g.world(1).release(0);
    REQUIRE(g.grab(1, sight, 0));
    g.step(0.4);
    REQUIRE(g.world(1).join(0, g.thing(1, gun)));
    g.world(1).release(0);
    g.world(1).release(1);
    g.order("a gun with a magazine and a sight lies there");
    CHECK_EQ(g.world(2).find_soul(gun)->group->size(), size_t(3));
    // The whole of it changes hands, whatever part is gripped.
    REQUIRE(g.grab(2, magazine));
    g.order("ben has it at the magazine");
    for (Soul s : {gun, magazine, sight}) CHECK_EQ(int(g.owner(s)), 2);
    REQUIRE(g.world(2).split(0));
    g.order("something is taken off");
    g.world(2).release(0);
    g.order("and everything lies around");
}

TEST(Groups_APairOfWhichOnlyOneWasSeen) {
    // Ben has no picture of the sight, so there the object itself follows anna's hand, and when she puts it on her gun he makes both: the gun is not
    // seen, for of that he has a picture. She takes the sight off, lets the gun fall, and puts the sight into her bag. He makes the gun anew, and
    // nothing of that pair is left.
    int tried = 0;
    for (u64 seed = 1; seed < 25; seed++) {
        Game g(3, {.seed = seed, .loose = 0, .keyed = 0, .enemies = 0});
        World &anna = g.world(1), &ben = g.world(2);
        const Soul gun = g.lying(1, kGun), sight = g.lying(1, kSight), bag = g.lying(1, kBag);
        ben.mischief.ghost_fails = 1;
        REQUIRE(g.grab(1, sight, 0));
        g.order("she has the sight");
        ben.mischief.ghost_fails = 1e-9;  // of the sight he still has none
        ben.mischief.slowest_build = 40;
        REQUIRE(g.grab(1, gun, 1));
        g.order("and the gun");
        REQUIRE(anna.join(0, g.thing(1, gun)));
        anna.release(1);
        g.order("the sight is on the gun");
        const bool hidden = ben.find_soul(gun) && ben.find_soul(gun)->hidden;
        REQUIRE(anna.split(0));
        if (!hidden || anna.in_hand(0).front() != g.thing(1, sight)) continue;
        tried++;
        g.step(0.05 + 0.02 * double(seed));
        REQUIRE(anna.put_in_bag(0, g.thing(1, bag)));
        g.order("the sight is in the bag, and the gun lies there");
    }
    CHECK(tried > 5);
}

TEST(Groups_AMagazineSlidesOutByItself) {
    Game g(3);
    const Soul gun = g.lying(1, kGun), magazine = g.lying(1, kMagazine);
    REQUIRE(g.grab(1, gun, 1) && g.grab(1, magazine, 0));
    g.step(0.3);
    REQUIRE(g.world(1).join(0, g.thing(1, gun), true));
    g.world(1).release(0);
    g.world(1).release(1);
    REQUIRE(g.until(10, [&] { return g.world(1).find_soul(gun)->group == nullptr; }));
    g.order("it has fallen out");
    CHECK(g.place(magazine).kind == Place::Kind::Free);
}

TEST(Groups_WhatHasComeOffHereAloneStandsForItself) {
    // Anna has clipped two magazines together. On ben's machine, and nowhere else, they come apart, and before anybody has noticed that he
    // clips his own to one of them. The other one lies there now, and belongs to nothing.
    int tried = 0;
    for (u64 seed = 1; seed < 9; seed++) {
        Game g(3, {.seed = seed, .loose = 2});
        const Soul one = g.lying(1, kMagazine), other = g.lying(1, kMagazine), his = g.lying(2, kMagazine);
        REQUIRE(g.grab(1, one));
        g.step(0.3);
        REQUIRE(g.until(1, [&] { return g.world(1).join(0, g.thing(1, other)); }));
        g.world(1).release(0);
        REQUIRE(g.grab(2, his));
        g.order("two of them lie there as one, and ben has his own");
        const Soul leads = g.place(one).kind == Place::Kind::Part ? other : one;
        g.world(2).mischief.restless = 1e6;
        g.one();
        g.world(2).mischief.restless = 0;
        if (g.world(2).find_soul(leads)->group || !g.until(0.4, [&] { return g.world(2).join(0, g.thing(2, leads)); })) continue;
        tried++;
        g.world(2).release(0);
        g.order("ben's has one of them on it");
        const Soul rest = leads == one ? other : one;
        CHECK(g.place(rest).kind == Place::Kind::Free && int(g.owner(rest)) == 2);
    }
    CHECK_MSG(tried >= 3, "only %d times", tried);
}

TEST(Groups_TheHostClipsAFriendsMagazineToHisOwn) {
    // He has shot with it, which is written down only now and then while it is in his hand. So when he clips hers to it, which lies there, all of it
    // is told in the same frame in which hers becomes his. They stay together in his hand as they are, also when he ends the session right after
    // that.
    for (const double shot_before : {0.1, 0.6})
        for (const int ends_after : {-1, 0, 1, 20}) {
            Game g(2, {.loose = 0, .keyed = 0, .enemies = 0});
            const Soul his = g.lying(0, kMagazine), hers = g.lying(1, kMagazine);
            REQUIRE(g.grab(0, his));
            g.order("each has a magazine, and he has his in his hand");
            const std::vector<Soul> inside = g.world(0).find_soul(hers)->rounds;
            const Thing lies_there = g.thing(0, hers);
            REQUIRE(g.world(0).fire(0));
            g.step(0.5);
            REQUIRE(g.world(0).fire(0));
            g.step(shot_before);
            REQUIRE(g.world(0).join(0, lies_there));
            g.one();
            const auto together = [&](const char* when) {
                const Object* o = g.world(0).find_soul(hers);
                REQUIRE_MSG(o, "%s hers is gone", when);
                CHECK_MSG(o->id == lies_there, "%s it is another one", when);
                CHECK_MSG(o->stand == Object::Stand::Live && o->group && o->group == g.world(0).find_soul(his)->group && g.world(0).holds(0), "%s: %s", when, g.world(0).describe(o->id).c_str());
                CHECK_MSG(o->rounds == inside, "%s something is missing in it", when);
            };
            together("in the next frame");
            if (ends_after < 0) {
                g.order("they are one thing");
                together("after a while");
                CHECK(g.place(hers).kind == Place::Kind::Part || g.place(his).kind == Place::Kind::Part);
                continue;
            }
            for (int i = 0; i < ends_after; i++) g.one();
            g.check_the_end();
            REQUIRE_MSG(g.ok(), "%s", g.report().c_str());
            together("at the end");
        }
}

TEST(Rounds_IntoAMagazineAndOutAgain) {
    Game g(2);
    const Soul magazine = g.lying(1, kMagazine), round = g.lying(0, kRound);
    const size_t before = g.rounds(1, magazine);
    REQUIRE(g.grab(1, magazine, 1) && g.grab(1, round, 0));
    // The guards say no until the host has answered.
    CHECK(!g.world(1).load(0, g.thing(1, magazine)));
    REQUIRE(g.until(1, [&] { return g.world(1).load(0, g.thing(1, magazine)); }));
    g.order("loaded");
    CHECK_EQ(g.entity(round), EntityId(0));
    g.world(1).release(1);
    g.order("the magazine lies there");
    CHECK_EQ(g.rounds(0, magazine), before + 1);
    REQUIRE(g.grab(0, magazine));
    g.step(0.3);
    REQUIRE(g.world(0).eject(0));
    g.order("one round comes out");
    CHECK(g.entity(round) != 0);
}

TEST(Rounds_IntoAMagazineThatLiesThere) {
    Game g(2);
    const Soul magazine = g.lying(0, kMagazine), round = g.lying(1, kRound);
    REQUIRE(g.grab(1, round));
    g.step(0.4);
    REQUIRE(g.until(1, [&] { return g.world(1).load(0, g.thing(1, magazine)); }));
    g.order("loaded");
    CHECK(g.place(magazine).kind == Place::Kind::Free);
}

TEST(Races_ARoundOutOfAGunThatIsNotMine) {
    // Both have the magazine for a moment, and one of them takes a round out of it at once.
    for (u64 seed = 1; seed < 9; seed++) {
        Game g(3, {.seed = seed});
        const Soul magazine = g.lying(0, kMagazine);
        REQUIRE(g.grab(1, magazine) && g.grab(2, magazine));
        REQUIRE(g.world(1).eject(0) && g.world(2).eject(0));
        g.one();
        g.world(1).eject(0);
        g.order("each round is there once");
    }
}

TEST(Races_ARoundOutOfWhatHeHasTakenOffIt) {
    // He takes her gun out of her holster while she locks it there, takes it apart and ejects a round, all before he has heard that it stays hers. The game does not say where the round comes from.
    int ejected = 0;
    for (u64 seed = 1; seed < 13; seed++) {
        Game g(2, {.seed = seed});
        const Soul gun = g.lying(0, kGun), magazine = g.lying(0, kMagazine);
        REQUIRE(g.grab(0, magazine) && g.world(0).join(0, g.thing(0, gun)));
        g.world(0).release(0);
        g.order("the magazine is in the gun");
        REQUIRE(g.grab(0, gun) && g.world(0).store(0, 0));
        g.order("it is in her holster");
        g.net.way[1].latency = 0.2;
        World& w = g.world(1);
        REQUIRE(g.world(0).lock(0) && w.grab_handle(0, g.id(gun)));
        g.step(0.1);
        w.mischief.silent_births = 1;
        const bool out = w.split(0) && (g.one(), w.eject(0));
        ejected += out;
        g.step(1);
        g.net.way[1].latency = 0.02;
        g.order(out ? "it is hers, with every round" : "it is hers");
    }
    CHECK_MSG(ejected > 2, "%d", ejected);
}

TEST(Races_ARoundPulledOutOfWhatLiesThere) {
    // Nobody grips the magazine itself. Whoever has a round of it in his fingers has to have the magazine first.
    for (int owner = 0; owner < 2; owner++)
        for (u64 seed = 1; seed < 9; seed++) {
            Game g(3, {.seed = seed});
            const Soul magazine = g.lying(owner, kMagazine);
            const size_t before = g.rounds(0, magazine);
            REQUIRE(g.world(2).pull(0, g.thing(2, magazine)));
            g.order("one is in ben's hand");
            CHECK_EQ(int(g.owner(magazine)), 2);
            CHECK_EQ(g.world(2).in_hand(0).size(), 1u);
            for (int i = 0; i < 3; i++) CHECK_EQ(g.rounds(i, magazine), before - 1);
            // Two at once, and one of them already owns it.
            REQUIRE(g.world(1).pull(0, g.thing(1, magazine)) && g.world(2).pull(1, g.thing(2, magazine)));
            g.order("each round is there once");
            for (int i = 0; i < 3; i++) CHECK_EQ(g.rounds(i, magazine), before - 2);
        }
}

TEST(Races_TwoRoundsPulledOutAtOnce) {
    // Of a gun with two barrels both shells come at once. The hand has one of them, and the other one follows a moment later.
    for (const bool first : {true, false})
        for (int owner = 0; owner < 2; owner++) {
            Game g(3);
            const Soul gun = g.revolver(owner, 2);
            World& ben = g.world(2);
            const auto falls_out = [&] {
                Object& o = *ben.find_soul(gun);
                Object& r = ben.make(kRound, o.pose.p, Origin::Play, 0, o.rounds.back());
                r.from = o.id;
                r.rounds.clear();
                o.rounds.pop_back();
            };
            if (first) falls_out();
            REQUIRE(ben.pull(0, g.thing(2, gun)));
            if (!first) falls_out();
            g.order("both are there once");
            CHECK_EQ(int(g.owner(gun)), 2);
            for (int i = 0; i < 3; i++) CHECK_EQ(g.rounds(i, gun), 0u);
        }
}

TEST(Races_ARoundPulledOutOfWhatSomebodyTakes) {
    // He grips the magazine in the same moment, or a little before or after.
    for (int wait = -4; wait <= 4; wait++)
        for (int owner = 0; owner < 3; owner++) {
            Game g(3);
            const Soul magazine = g.lying(owner, kMagazine);
            for (int i = 0; i < 9; i++) {
                if (i == 4) g.world(2).pull(0, g.thing(2, magazine));
                if (i == 4 + wait) REQUIRE(g.grab(1, magazine));
                g.one();
            }
            g.order("each round is there once");
        }
}

TEST(Races_ARoundPulledOutOfAMagazineThatHasSlidOut) {
    // Her magazine was only half in the gun that lies there, and has slid out by itself. He has not heard of it, and pulls a round
    // out of it. Then both are his, as she has written them down: that round is still in there.
    int tried = 0;
    for (u64 seed = 1; seed < 30; seed++) {
        Game g(3, {.seed = seed});
        const Soul gun = g.lying(1, kGun), magazine = g.lying(1, kMagazine);
        REQUIRE(g.grab(1, magazine));
        g.step(0.3);
        REQUIRE(g.until(1, [&] { return g.world(1).join(0, g.thing(1, gun), true); }));
        g.world(1).release(0);
        g.step(0.1);
        // The host has just heard of it, and he hears a little later.
        REQUIRE(g.until(5, [&] { return g.place(magazine).kind != Place::Kind::Part; }));
        const Object* his = g.world(2).find_soul(magazine);
        if (!his || !his->group || !g.world(2).pull(0, his->id)) continue;
        tried++;
        g.order("each round is there once");
    }
    CHECK_MSG(tried >= 5, "only %d times", tried);
}

TEST(Races_ItSlidesOutWhileSomebodyTakesTheGun) {
    // Ben's gun lies there with a magazine that is only half in, and anna takes it. In that moment the magazine slides out of it on his
    // machine, he catches it and puts it into his stash, all before he hears that the gun was hers with that magazine in it.
    int tried = 0;
    for (u64 seed = 1; seed < 120; seed++) {
        Game g(3, {.seed = seed, .way = {.latency = 0.05}});
        World& ben = g.world(2);
        const Soul gun = g.lying(2, kGun), magazine = g.lying(2, kMagazine);
        REQUIRE(g.grab(2, magazine));
        g.step(0.3);
        REQUIRE(g.until(1, [&] { return ben.join(0, g.thing(2, gun), true); }));
        ben.release(0);
        ben.mischief.trembles = 0.0001f;  // so it is looked at in every frame
        const Object* his = nullptr;
        if (!g.until(1, [&] { return g.grab(1, gun); }) || !(his = ben.find_soul(magazine)) || !his->group) continue;
        // In the frame in which it comes off, or in the next one.
        int off = 0;
        for (int i = 0; i < 9; i++) {
            g.one();
            const Object* o = ben.find_soul(magazine);
            if (!o || o->group) continue;
            if (off++ == int(seed % 2)) tried += ben.grab(0, o->id);
            else if (ben.holds(0)) ben.put_in_stash(0);
        }
        ben.mischief.trembles = 0;
        g.order("each is there once");
    }
    CHECK_MSG(tried >= 3, "only %d times", tried);
}

TEST(Races_ARoundOutOfWhatIsStillBeingMadeForHer) {
    // The host has the magazine in his hand, and she sees the object itself there, because there is no picture of it. She pulls a
    // round out of it, which does not count, asks him for it and gets it. What she has got has to be made first, with that round.
    // What she pulls out of the old one until then is in there as well.
    int tried = 0;
    for (int wait = 0; wait < 60; wait += 5) {
        Game g(3);
        World& anna = g.world(1);
        anna.mischief.ghost_fails = 1;
        anna.mischief.slowest_build = 60;
        const Soul magazine = g.lying(0, kMagazine);
        while (g.rounds(0, magazine) < 4) g.world(0).find_soul(magazine)->rounds.push_back(g.ledger.create("one more in it"));
        REQUIRE(g.grab(0, magazine));
        g.order("in the host's hand");
        REQUIRE(anna.pull(1, g.thing(1, magazine)));
        g.step(0.1);
        REQUIRE(g.grab(1, magazine));
        REQUIRE(g.until(1, [&] { return int(g.owner(magazine)) == 1; }));
        for (int i = 0; i < wait; i++) g.one();
        const Object* old = anna.find_soul(magazine);
        if (!old || old->stand == Object::Stand::Live || !anna.pull(1, old->id)) continue;
        tried++;
        g.order("each round is there once");
    }
    CHECK_MSG(tried >= 3, "only %d times", tried);
}

TEST(Races_ARoundOutOfWhatHerOtherHandGetsOutOfHisHolster) {
    // The same, and her right hand is closed around it and has asked him for it. He puts it into his holster instead, so her hand takes it out of there; and in the frame in which it does that her left one
    // pulls a round out of what still stands there. What she gets is made anew, with that round in it.
    int tried = 0;
    for (const double way : {0.02, 0.05})
        for (int wait = 0; wait < 16; wait++) {
            Game g(3, {.way = {.latency = way}});
            World &anna = g.world(1), &he = g.world(2);
            anna.mischief.ghost_fails = 1;
            const Soul magazine = g.lying(2, kMagazine);
            while (g.rounds(2, magazine) < 4) he.find_soul(magazine)->rounds.push_back(g.ledger.create("one more in it"));
            REQUIRE(g.grab(2, magazine));
            g.order("in his hand");
            REQUIRE(anna.grab(0, g.thing(1, magazine)) && he.store(0, 0));
            for (int i = 0; i < wait; i++) g.one();
            const Object* old = anna.find_soul(magazine);
            if (old && old->stand != Object::Stand::Live) tried += anna.pull(1, old->id);
            g.order("each round is there once");
        }
    CHECK_MSG(tried >= 6, "only %d times", tried);
}

TEST(Rails_WhatFallsOutOfThemIsNothing) {
    // A revolver lies there open, and the game lets the rounds fall out of it on every machine.
    for (int owner = 0; owner < 2; owner++) {
        Game g(3);
        const Soul gun = g.revolver(owner, 6);
        for (int i = 0; i < 3; i++) g.world(i).mischief.spills = i == owner ? 0 : 30;
        g.step(1);
        for (int i = 0; i < 3; i++) g.world(i).mischief.spills = 0;
        g.order("where it belongs nothing has fallen");
        for (int i = 0; i < 3; i++) CHECK_EQ(g.rounds(i, gun), 6u);
        CHECK_EQ(int(g.owner(gun)), owner);
        g.world(owner).mischief.spills = 1e9;
        g.one();
        g.one();
        g.world(owner).mischief.spills = 0;
        g.order("two lie there now");
        for (int i = 0; i < 3; i++) CHECK_EQ(g.rounds(i, gun), 4u);
        CHECK_EQ(int(g.owner(gun)), owner);
    }
}

TEST(Races_ARoundFallsOutWhileSomebodyTakesIt) {
    for (int wait = -4; wait <= 4; wait++)
        for (int owner = 0; owner < 2; owner++) {
            Game g(3);
            const Soul gun = g.revolver(owner, 6);
            for (int i = 0; i < 9; i++) {
                g.world(owner).mischief.spills = i == 4 ? 1e9 : 0;
                if (i == 4 + wait && !g.grab(2, gun)) g.reach(2, gun);
                g.one();
            }
            g.order("each round is there once");
        }
}

TEST(Races_ARoundFallsOutOfWhatAnEnemyDrops) {
    // Ben has reached for the gun in the hand of an enemy. The enemy drops it, a round falls out of it, and in that very frame the host
    // hears that ben wants it.
    int given = 0;
    for (int wait = 0; wait < 8; wait++)
        for (int later = 0; later < 3; later++) {
            Game g(2, {.enemies = 1});
            const Soul gun = g.revolver(0, 6);
            const Thing t = g.thing(0, gun);
            g.world(0).enemy_takes(t, g.enemies.front());
            REQUIRE(g.host().core->with_enemy(t, g.enemies.front(), Place::Kind::EnemyHand, 1, {}));
            g.order("an enemy has it");
            REQUIRE(g.reach(1, gun));
            for (int i = 0; i < 12; i++) {
                if (i == wait && g.world(0).find(t)->enemy) {
                    g.host().core->let_go(t);
                    g.world(0).enemy_drops(t);
                }
                g.world(0).mischief.spills = i == wait + later ? 1e9 : 0;
                g.one();
            }
            g.order("each round is there once");
            given += g.holds(1, gun);
        }
    CHECK_MSG(given >= 6, "ben has got it %d times", given);
}

TEST(Rails_WhatFallsOutEverywhereIsBuiltOnce) {
    // The same rounds fall out on all machines, and the owner says so in a moment. Nobody builds the full gun once more until then.
    for (int owner = 0; owner < 2; owner++) {
        Game g(3);
        const Soul gun = g.revolver(owner, 6);
        int before[3];
        for (int i = 0; i < 3; i++) before[i] = g.world(i).builds;
        for (int i = 0; i < 3; i++) g.world(i).mischief.spills = 1e9;
        g.one();
        for (int i = 0; i < 3; i++) g.world(i).mischief.spills = 0;
        g.order("one round lies there");
        for (int i = 0; i < 3; i++) {
            CHECK_EQ(g.rounds(i, gun), 5u);
            if (i != owner) CHECK_MSG(g.world(i).builds - before[i] <= 2, "machine %d has built %d things", i, g.world(i).builds - before[i]);  // the gun and the round
        }
    }
}

TEST(Trouble_WhatIsNewIsNotMadeToWait) {
    // What stands on ben's machine has fallen apart again and again, so he waits longer and longer before he builds it anew. Then
    // its owner changes something about it: that is another thing, and nobody has tried to build that yet.
    Game g(3);
    const Soul gun = g.revolver(0, 6);
    g.world(2).mischief.spills = 30;
    g.step(8);
    g.world(2).mischief.spills = 0;
    REQUIRE(g.world(0).toggle_laser(g.thing(0, gun)));
    g.step(1.2);
    CHECK(g.world(2).find_soul(gun)->laser);
    g.order("it is as its owner has it");
}

TEST(Rails_WhatHasLostSomethingThereIsNotGivenAway) {
    // Nothing has fallen out of the gun of its owner. Whoever takes it a moment later gets it with all of its rounds.
    for (int wait = 0; wait < 12; wait++) {
        Game g(3);
        const Soul gun = g.revolver(0, 6);
        g.world(1).mischief.spills = 1e9;
        g.one();
        g.world(1).mischief.spills = 0;
        for (int i = 0; i < wait; i++) g.one();
        g.grab(1, gun);
        g.order("nothing is lost");
        CHECK_EQ(g.rounds(0, gun), 6u);
    }
}

TEST(World_WhatFallsOutOfWhatStaysBehindStaysBehind) {
    // Ben has gripped it when the hub was over already: whether it is his nobody will ever say. So it stays behind, with all that
    // falls out of it.
    for (int owner = 0; owner < 2; owner++)
        for (u64 seed = 1; seed < 9; seed++) {
            Game g(3, {.seed = seed, .hub = true});
            const Soul gun = g.revolver(owner, 6);
            REQUIRE(g.grab(2, gun));
            g.one();
            g.change_scene();
            g.world(2).mischief.spills = 20;
            g.step(2);
            g.world(2).mischief.spills = 0;
            g.order("each round is there once");
        }
}

TEST(Races_ARoundOutOfWhatOnlyHisLevelHasMade) {
    // The world is open for him in a moment. Until then the things of his own level stand there, and the host's will come instead.
    int tried = 0;
    for (int wait = 0; wait < 40; wait++) {
        Game g(2);
        g.change_scene();
        REQUIRE(g.until(5, [&] { return !g.at(1).playing() && g.world(1).objects().size() > 4; }));
        for (int i = 0; i < wait; i++) g.one();
        if (g.at(1).playing()) break;
        for (Thing t : g.world(1).in_reach())
            if (const Object* o = g.world(1).find(t); o->soul == 0 && g.world(1).pull(0, t)) {
                tried++;
                break;
            }
        g.order("nothing of his own level is left");
    }
    CHECK_MSG(tried > 0, "he had nothing to pull a round out of");
}

TEST(Races_ABoxIsOpenedTwice) {
    for (u64 seed = 1; seed < 9; seed++) {
        Game g(3, {.seed = seed});
        const Soul box = g.lying(0, kBox);
        REQUIRE(g.grab(1, box) && g.grab(2, box));
        g.one();
        REQUIRE(g.world(1).open_box(0));
        g.one();
        REQUIRE(g.world(2).open_box(0));
        g.order("three rounds");
    }
}

TEST(Bags_InAndOut) {
    Game g(3);
    const Soul bag = g.lying(0, kBag), thing = g.lying(1, kGun);
    REQUIRE(g.grab(1, thing));
    g.step(0.3);
    REQUIRE(g.world(1).put_in_bag(0, g.thing(1, bag)));
    g.order("in the bag that lies there");
    CHECK_EQ(g.entity(thing), EntityId(0));
    CHECK_EQ(g.world(2).find_soul(bag)->stored.size(), size_t(1));
    REQUIRE(g.world(2).take_from_bag(0, g.thing(2, bag)));
    g.order("ben has taken it out");
    CHECK(g.holds(2, thing));
    CHECK_EQ(g.world(1).find_soul(bag)->stored.size(), size_t(0));
}

TEST(Bags_TwoTakeTheSameThing) {
    for (u64 seed = 1; seed < 9; seed++) {
        Game g(3, {.seed = seed});
        const Soul bag = g.lying(0, kBag), thing = g.lying(0, kJunk);
        REQUIRE(g.grab(0, thing));
        g.step(0.2);
        REQUIRE(g.world(0).put_in_bag(0, g.thing(0, bag)));
        g.order("in the bag");
        REQUIRE(g.world(1).take_from_bag(0, g.thing(1, bag)) && g.world(2).take_from_bag(0, g.thing(2, bag)));
        g.order("one of them has it");
        CHECK_EQ(int(g.holds(1, thing)) + int(g.holds(2, thing)), 1);
    }
}

TEST(Bags_OutOfOneAndIntoAnother) {
    // Anna and ben take the same thing out of the same bag. He puts it into the one in his other hand, and lets go of that,
    // all before he knows whether the thing is his. Sometimes he has it out again a moment later.
    int tried = 0;
    for (int faster = 1; faster < 3; faster++)
        for (int lets_go = 0; lets_go < 7; lets_go += 2)
            for (int out_again = 0; out_again < 16; out_again += 3) {
                Game g(3, {.way = {.latency = 0.12}});
                const Soul bag = g.lying(0, kBag), his = g.lying(2, kBag), thing = g.lying(0, kJunk);
                REQUIRE(g.grab(0, thing));
                g.step(0.3);
                REQUIRE(g.world(0).put_in_bag(0, g.thing(0, bag)) && g.grab(2, his, 1));
                g.order("one in the bag, the other bag in his hand");
                REQUIRE(g.world(faster).take_from_bag(0, g.thing(faster, bag)));
                g.one();
                REQUIRE(g.world(3 - faster).take_from_bag(0, g.thing(3 - faster, bag)));
                g.one();
                REQUIRE(g.world(2).put_in_bag(0, g.thing(2, his)));
                for (int i = 0; i < lets_go; i++) g.one();
                g.world(2).release(1);
                tried += g.at(2).registry->find(g.id(bag))->claiming;
                for (int i = 0; i < out_again; i++) g.one();
                if (out_again) g.world(2).take_from_bag(0, g.thing(2, his));
                g.order("it is there once");
            }
    CHECK_MSG(tried >= 40, "only %d times", tried);
}

TEST(Bags_OneThatHangsInTheAirStaysWhereItIs) {
    // Its owner has opened it and fixed it in the air, as one uses a backpack. A friend takes something out of it and puts something in: it
    // hangs there still, and is his whose it was, for the game lets it fall when its owner is far away. A hand that only touches it takes
    // nothing. Only when somebody grips the bag itself it is his.
    for (const bool hub : {false, true})
        for (int owner = 0; owner < 2; owner++) {
            Game g(3, {.hub = hub, .loose = 0, .keyed = 0, .enemies = 0});
            const Soul bag = g.lying(owner, kBag), knife = g.lying(owner, kJunk), round = g.lying(2, kRound);
            World &his = g.world(owner), &ben = g.world(2);
            REQUIRE(g.grab(owner, knife, 1) && g.grab(owner, bag));
            g.step(0.3);
            REQUIRE(his.put_in_bag(1, g.thing(owner, bag)) && his.hang_up(0));
            his.release(0);
            const auto hangs = [&](const char* when, int whose) {
                g.order(when);
                for (int i = 0; i < 3; i++) CHECK_MSG(g.world(i).find_soul(bag)->hangs, "%s it falls for player %d", when, i);
                CHECK_MSG(int(g.owner(bag)) == whose, "%s it belongs to %d", when, int(g.owner(bag)));
            };
            hangs("he has hung it up:", owner);
            CHECK(!g.at(2).core->wake(g.thing(2, bag)));
            hangs("ben has touched it:", owner);
            REQUIRE(ben.take_from_bag(0, g.thing(2, bag)));
            hangs("ben has taken the knife out of it:", owner);
            CHECK(g.holds(2, knife));
            ben.release(0);
            REQUIRE(g.grab(2, round));
            g.step(0.3);
            REQUIRE(ben.put_in_bag(0, g.thing(2, bag)));
            hangs("ben has put a round into it:", owner);
            CHECK_EQ(g.entity(round), EntityId(0));
            REQUIRE(g.grab(2, bag));
            hangs("ben has the bag itself:", 2);
            CHECK(g.holds(2, bag));
        }
}

TEST(Bags_OneAfterTheOtherOutOfAFriendsBag) {
    // The bag is his only as long as it takes to tell what he has taken out, and goes back to its owner. In the moment in which it does so he
    // reaches in once more, and has that thing as well.
    for (const bool hub : {true, false})
        for (int wait = 6; wait < 90; wait += 3) {
            Game g(2, {.hub = hub, .loose = 0, .keyed = 0, .enemies = 0});
            const Soul bag = g.lying(0, kBag), one = g.lying(0, kJunk), other = g.lying(0, kSight);
            for (Soul s : {one, other}) {
                REQUIRE(g.grab(0, s));
                g.step(0.3);
                REQUIRE(g.world(0).put_in_bag(0, g.thing(0, bag)));
                g.step(0.3);
            }
            REQUIRE(g.grab(0, bag) && g.world(0).hang_up(0));
            g.world(0).release(0);
            g.order("two things are in the bag");
            REQUIRE(g.world(1).take_from_bag(0, g.thing(1, bag)));
            for (int i = 0; i < wait; i++) g.one();
            REQUIRE(g.world(1).take_from_bag(1, g.thing(1, bag)));
            g.order("he has taken both");
            CHECK_MSG(g.holds(1, one) && g.holds(1, other), "%s, %d frames later: one of them goes back into the bag", hub ? "in the hub" : "in a level", wait);
            CHECK_EQ(int(g.owner(bag)), 0);
        }
}

TEST(Bags_TwoThingsChangePlaces) {
    // Each bag has something in it that has come out of the other one. They must not wait for each other for ever. One frame at
    // least is between taking and putting: no hand is faster.
    for (int owner = 0; owner < 3; owner++)
        for (int wait = 1; wait < 6; wait++) {
            Game g(3, {.way = {.latency = 0.05}});
            const Soul one = g.lying(owner, kBag), other = g.lying(owner, kBag), junk = g.lying(0, kJunk), round = g.lying(0, kRound);
            REQUIRE(g.grab(0, junk, 0) && g.grab(0, round, 1));
            g.step(0.4);
            REQUIRE(g.world(0).put_in_bag(0, g.thing(0, one)) && g.world(0).put_in_bag(1, g.thing(0, other)));
            g.order("one thing in each bag");
            World& ben = g.world(2);
            REQUIRE(ben.take_from_bag(0, g.thing(2, one)) && ben.take_from_bag(1, g.thing(2, other)));
            for (int i = 0; i < wait; i++) g.one();
            REQUIRE(ben.put_in_bag(0, g.thing(2, other)) && ben.put_in_bag(1, g.thing(2, one)));
            g.order("they have changed places");
            for (int m = 0; m < 3; m++) {
                CHECK_EQ(g.world(m).find_soul(junk)->inside, g.thing(m, other));
                CHECK_EQ(g.world(m).find_soul(round)->inside, g.thing(m, one));
            }
        }
}

TEST(Bags_OutOfItAndOutOfTheHandAtOnce) {
    // It is in her hand for less than a frame, so nobody sees it there. Meanwhile ben takes the bag, with the thing in it. `anew`: hers cannot be changed any more, and another one is made for it.
    for (const bool anew : {false, true})
    for (int head_start = -6; head_start < 12; head_start++) {
        Game g(3);
        g.world(1).mischief.changes_fail = anew;
        const Soul bag = g.lying(1, kBag), thing = g.lying(1, kJunk);
        REQUIRE(g.grab(1, thing));
        g.step(0.3);
        REQUIRE(g.world(1).put_in_bag(0, g.thing(1, bag)));
        g.order("in the bag");
        const auto ben = [&] { g.grab(2, bag); };
        const auto anna = [&] {
            if (g.world(1).take_from_bag(0, g.thing(1, bag))) g.world(1).release(0);
        };
        head_start < 0 ? anna() : ben();
        for (int i = 0; i < std::abs(head_start); i++) g.one();
        head_start < 0 ? ben() : anna();
        g.order("it is there once");
    }
}
TEST(Bags_OutOfAFriendsBagAndOutOfTheHandAtOnce) {
    // The same with a bag of ben's. He puts something else into it meanwhile, so it is made anew on her machine.
    for (int head_start = -10; head_start < 16; head_start++) {
        Game g(3);
        const Soul bag = g.lying(2, kBag), thing = g.lying(2, kJunk), other = g.lying(2, kJunk);
        REQUIRE(g.grab(2, thing));
        g.step(0.3);
        REQUIRE(g.world(2).put_in_bag(0, g.thing(2, bag)));
        g.order("in the bag");
        REQUIRE(g.grab(2, other));
        g.step(0.3);
        const auto ben = [&] { g.world(2).put_in_bag(0, g.thing(2, bag)); };
        const auto anna = [&] {
            if (g.world(1).take_from_bag(0, g.thing(1, bag))) g.world(1).release(0);
        };
        head_start < 0 ? anna() : ben();
        for (int i = 0; i < std::abs(head_start); i++) g.one();
        head_start < 0 ? ben() : anna();
        g.order("it is there once");
    }
}
TEST(Bags_SomebodyTakesTheBagWhileIFillIt) {
    // It is her own bag, but it lies there for everybody: ben can have been faster.
    for (int head_start = -4; head_start < 9; head_start++) {
        Game g(3);
        const Soul bag = g.lying(1, kBag), thing = g.lying(1, kJunk);
        REQUIRE(g.grab(1, thing));
        g.step(0.3);
        const auto ben = [&] { g.grab(2, bag); };
        const auto anna = [&] { g.world(1).put_in_bag(0, g.thing(1, bag)); };
        head_start < 0 ? anna() : ben();
        for (int i = 0; i < std::abs(head_start); i++) g.one();
        head_start < 0 ? ben() : anna();
        g.order("nothing is lost");
        CHECK(g.world(2).find_soul(bag) != nullptr);
    }
}

TEST(Bags_ABeltWithPockets) {
    Game g(2);
    const Soul belt = g.lying(1, kBelt), thing = g.lying(1, kMagazine);
    REQUIRE(g.grab(1, belt, 1));
    g.step(0.2);
    REQUIRE(g.world(1).wear(1));
    g.order("anna wears it");
    CHECK_EQ(g.entity(belt), EntityId(0));
    // Something goes into a pocket: the friend sees it at her side.
    REQUIRE(g.grab(1, thing));
    g.step(0.2);
    Object& b = *g.world(1).find_soul(belt);
    g.world(1).take_away(g.thing(1, thing));
    g.world(1).find_soul(thing)->inside = b.id;
    b.stored.push_back(g.thing(1, thing));
    g.order("in a pocket of her belt");
    CHECK(g.place(thing).kind == Place::Kind::Slot);
    REQUIRE(g.world(1).take_off(0));
    g.order("the belt is off, with what is in it");
    CHECK_EQ(g.entity(thing), EntityId(0));
    g.world(1).release(0);
    g.order("it lies there");
    CHECK_EQ(g.world(0).find_soul(belt)->stored.size(), size_t(1));
}

TEST(Machines_UseThingsUpOnlyWhenAllAreMine) {
    Game g(3);
    const Soul a = g.lying(0, kJunk), b = g.lying(1, kJunk), c = g.lying(2, kJunk);
    int yes = 0, no = 0;
    const auto count = [&](bool ours) { (ours ? yes : no)++; };
    g.at(1).core->take_first({g.thing(1, a), g.thing(1, b), g.thing(1, c)}, count);
    CHECK_EQ(yes + no, 0);
    g.step(0.3);
    CHECK_EQ(yes, 1);
    g.order("they are given back when nobody uses them");
    REQUIRE(g.grab(2, c));
    g.step(0.3);
    g.at(1).core->take_first({g.thing(1, a), g.thing(1, c)}, count);
    g.step(0.3);
    CHECK_EQ(no, 1);
    g.order("nothing was taken");
    CHECK(g.holds(2, c));
    // Two machines want the same.
    g.world(2).release(0);
    g.order("free again");
    g.at(1).core->take_first({g.thing(1, a), g.thing(1, b)}, count);
    g.at(2).core->take_first({g.thing(2, b), g.thing(2, a)}, count);
    g.step(0.5);
    CHECK_EQ(yes, 2);
    CHECK_EQ(no, 2);
    g.order("one has got them");
}

TEST(Touch_WhatIPushMovesHere) {
    Game g(3);
    const Soul s = g.lying(0, kJunk);
    REQUIRE(g.at(1).core->wake(g.thing(1, s)));
    g.world(1).push(g.thing(1, s), {1, 0, 0});
    const Vec3 was = g.world(1).find_soul(s)->pose.p;
    g.order("pushed");
    CHECK_EQ(int(g.owner(s)), 1);
    CHECK(distance(was, g.world(2).find_soul(s)->pose.p) > 0.2f);
    // Not out of a hand.
    REQUIRE(g.grab(2, s));
    g.step(0.5);
    CHECK(!g.at(1).core->wake(g.thing(1, s)));
    g.order("in ben's hand");
}

/// Whose deed it is what a grenade does to a merchant goes by that (combat::whose_deed).
TEST(Touch_WhoHasHadItInHisHandLast) {
    Game g(3, {.enemies = 0});
    const Soul s = g.lying(0, kJunk);
    const auto hand = [&](int machine) { return int(g.at(machine).core->last_in_hand(g.id(s))); };
    CHECK_EQ(hand(0), int(rep::kNoPeer));
    CHECK_EQ(int(g.host().core->last_in_hand(12345)), int(rep::kNoPeer));
    for (const int who : {2, 0, 1}) {
        REQUIRE(g.grab(who, s));
        g.step(0.5);
        CHECK(hand(0) == who && hand(1) == who && hand(2) == who);
        g.world(who).release(0, true);
        g.order("thrown");
        // Somebody else strikes it away. It moves on his machine from now on, and he has not had it in his hand.
        const int other = (who + 1) % 3;
        REQUIRE(g.at(other).core->wake(g.thing(other, s)));
        g.world(other).push(g.thing(other, s), {1, 0, 0});
        g.order("struck away");
        CHECK_EQ(int(g.owner(s)), other);
        CHECK_MSG(hand(0) == who && hand(other) == who, "thrown by %d, struck away by %d: the last hand is %d's for the host", who, other, hand(0));
    }
    // It has gone off on the machine of whoever has struck it away. The word of that comes after its end.
    const EntityId id = g.id(s);
    const int owner = int(g.owner(s));
    REQUIRE(owner == 2);
    g.world(owner).use_up(g.thing(owner, s), "exploded");
    REQUIRE(g.until(1, [&] { return g.host().registry->find(id) == nullptr; }));
    CHECK_EQ(int(g.host().core->last_in_hand(id)), 1);
    CHECK_EQ(int(g.host().core->last_in_hand(rep::kNoEntity)), int(rep::kNoPeer));
    g.step(6);
    CHECK_EQ(int(g.host().core->last_in_hand(id)), int(rep::kNoPeer));
}

TEST(Rest_WhatTremblesIsNotWorthAWord) {
    // The physics never lets an open gun come to rest quite: a hair's breadth to and fro for as long as it lies there.
    Game g(2);
    const Soul gun = g.revolver(0, 2);
    const auto traffic = [&](double seconds) {
        size_t bytes = 0;
        g.net.tap = [&](PeerId, PeerId, rep::Channel, std::vector<u8>& message) {
            bytes += message.size();
            return true;
        };
        g.step(seconds);
        g.net.tap = nullptr;
        return bytes;
    };
    const auto apart = [&] { return distance(g.world(0).find_soul(gun)->pose.p, g.world(1).find_soul(gun)->pose.p); };
    const size_t calm = traffic(10);
    g.world(0).mischief.trembles = 0.0002f;
    const size_t trembling = traffic(10);
    std::printf("    ten seconds: %u bytes while everything lies still, %u while it trembles\n", unsigned(calm), unsigned(trembling));
    CHECK(trembling < calm + calm / 50);
    CHECK(apart() < 0.001f);
    // What creeps is followed all the same, and where it comes to rest is told exactly.
    g.world(0).mischief.trembles = 0;
    g.world(0).push(g.thing(0, gun), {0.004f, 0, 0});
    g.world(0).find_soul(gun)->moves_until = g.now + 3;
    for (int i = 0; i < 200; i++) {
        g.one();
        CHECK(apart() < 0.0015f);
    }
    g.order("it lies still");
    CHECK_MSG(apart() < 0.0002f, "%g mm apart", double(apart()) * 1000);
}

TEST(Hub_ATouchIsNotEnough) {
    // In the hub lies what has come out of somebody's stash. Whoever brushes against it does not get it. What the scene itself has
    // placed gives way there too, and in a level everything does.
    for (const bool hub : {false, true}) {
        Game g(2, {.hub = hub, .loose = 0, .keyed = 1, .enemies = 0});
        const Soul his = g.lying(0, kGun), target = g.key_souls.at(g.key(0));
        CHECK_EQ(g.at(1).core->wake(g.thing(1, his)), !hub);
        CHECK(g.at(1).core->wake(g.thing(1, target)));
        g.order("touched");
        CHECK_EQ(int(g.owner(his)), hub ? 0 : 1);
        CHECK_EQ(int(g.owner(target)), 1);
        REQUIRE(g.grab(1, his));
        g.order("gripped");
        CHECK_EQ(int(g.owner(his)), 1);
    }
}

TEST(Hub_WhatIsPutIntoAFriendsThingIsHis) {
    // His bag and his magazine lie there. A friend puts a knife into the one and a round into the other, and grips neither. They
    // would go into his stash with all that is in them. Into the gun he pushes a magazine that he goes on holding: that is a grip.
    for (int owner = 0; owner < 2; owner++) {
        Game g(3, {.hub = true, .loose = 0, .keyed = 0, .enemies = 0});
        const int friends = 1 - owner;
        World& w = g.world(friends);
        const Soul bag = g.lying(owner, kBag), gun = g.lying(owner, kGun), magazine = g.lying(owner, kMagazine);
        const size_t before = g.rounds(0, magazine);
        const auto into = [&](u16 def, auto&& put) {
            const Soul s = g.lying(friends, def);
            REQUIRE(g.grab(friends, s));
            g.step(0.3);
            REQUIRE(g.until(1, [&] { return put(); }));
            g.order("it is in there");
        };
        into(kJunk, [&] { return w.put_in_bag(0, g.thing(friends, bag)); });
        into(kRound, [&] { return w.load(0, g.thing(friends, magazine)); });
        into(kMagazine, [&] { return w.join(0, g.thing(friends, gun)); });
        CHECK_EQ(int(g.owner(gun)), friends);
        for (Soul s : {bag, magazine}) CHECK_MSG(int(g.owner(s)) == owner, "%s belongs to %d", g.ledger.story[s].c_str(), int(g.owner(s)));
        for (int i = 0; i < 3; i++) {
            CHECK_EQ(g.world(i).find_soul(bag)->stored.size(), 1u);
            CHECK_EQ(g.rounds(i, magazine), before + 1);
        }
    }
}

TEST(Hub_OneMoreRoundInTheMomentInWhichItGoesBack) {
    // He pulls a round out of a friend's magazine that lies there, and half a second later one more, just as it goes back.
    for (int wait = 30; wait < 48; wait++) {
        Game g(3, {.hub = true, .loose = 0, .keyed = 0, .enemies = 0});
        const Soul magazine = g.lying(1, kMagazine);
        const size_t before = g.rounds(1, magazine);
        World& ben = g.world(2);
        REQUIRE(ben.pull(0, g.thing(2, magazine)));
        g.one();
        ben.release(0);
        for (int i = 0; i < wait; i++) g.one();
        const bool again = ben.pull(0, g.thing(2, magazine));
        g.order("each round is there once");
        CHECK_EQ(int(g.owner(magazine)), 1);
        // Two if he has got it once more, one if that was too soon after it had gone.
        CHECK(g.rounds(1, magazine) == before - 1 || (again && g.rounds(1, magazine) == before - 2));
    }
}

TEST(Hub_ItGoesBackWhileSheTakesARoundOutOfIt) {
    // Ben has pulled a round out of anna's magazine. In the few frames in which it lies there and is on its way back to her she pulls
    // one out herself, and he at once another one. She has it by his gift, and not because she has asked for it: that came too
    // late, and nobody else has heard that it is in her hands.
    int pulled = 0;
    for (int wait = 24; wait < 64; wait++)
        for (int after = 2; after < 40; after += 6) {
            Game g(3, {.way = {.latency = 0.1}, .hub = true, .loose = 0, .keyed = 0, .enemies = 0});
            const Soul magazine = g.lying(1, kMagazine);
            World &anna = g.world(1), &ben = g.world(2);
            for (int i = 0; i < 3; i++) anna.find_soul(magazine)->rounds.push_back(g.ledger.create("one more in it"));
            g.order("with some more in it");
            REQUIRE(ben.pull(0, g.thing(2, magazine)));
            g.one();
            ben.release(0);
            for (int i = 0; i < wait; i++) g.one();
            const bool heard = g.at(1).registry->find(g.entity(magazine))->owner == 1;
            if (anna.pull(0, g.thing(1, magazine)) && !heard) pulled++;
            for (int i = 0; i < after; i++) g.one();
            ben.pull(0, g.thing(2, magazine));
            g.may_be_invisible = 1.5;
            g.order("each round is there once");
        }
    CHECK_MSG(pulled > 3, "only %d times", pulled);
}

TEST(Hub_WhatHeGripsHimselfStaysHis) {
    // He puts something into a friend's bag and takes the bag up a moment later. And whoever has lent something without knowing it
    // can be gone when it comes back.
    for (int wait = 1; wait < 60; wait += 7) {
        Game g(3, {.hub = true, .loose = 0, .keyed = 0, .enemies = 0});
        const Soul bag = g.lying(2, kBag), knife = g.lying(1, kJunk);
        REQUIRE(g.grab(1, knife));
        g.step(0.3);
        REQUIRE(g.world(1).put_in_bag(0, g.thing(1, bag)));
        for (int i = 0; i < wait; i++) g.one();
        if (wait % 2) {
            if (!g.grab(1, bag)) g.reach(1, bag);
            g.order("in his hand");
            CHECK_EQ(int(g.owner(bag)), 1);
        } else {
            g.at(2).vanish();
            g.order("its owner is gone");
        }
    }
}

TEST(Death_HandsOpenHolstersDoNot) {
    Game g(2);
    const Soul a = g.lying(1, kGun), b = g.lying(1, kMagazine), c = g.lying(1, kJunk);
    REQUIRE(g.grab(1, a));
    g.step(0.2);
    REQUIRE(g.world(1).store(0, 2) && g.grab(1, b) && g.grab(1, c, 1));
    g.step(0.5);
    g.at(1).core->drop_everything();
    g.order("anna is dead");
    CHECK(g.place(a).kind == Place::Kind::Slot);
    CHECK(g.place(b).kind == Place::Kind::Free);
    CHECK(g.place(c).kind == Place::Kind::Free);
}

TEST(Death_NothingComesIntoADeadHand) {
    // Ben closes his hand around the gun in anna's, or in an enemy's, is shot in this moment, and goes on squeezing.
    for (const bool from_enemy : {false, true})
        for (const double way : {0.02, 0.05})
            for (int frames = 0; frames < 16; frames += 3) {
                Game g(2, {.way = {.latency = way}, .loose = 0, .keyed = 0, .enemies = 1});
                const Soul gun = from_enemy ? of_an_enemy(g) : g.lying(0, kGun);
                if (!from_enemy) {
                    REQUIRE(g.grab(0, gun));
                    g.order("she holds it");
                }
                REQUIRE(g.reach(1, gun));
                for (int i = 0; i < frames; i++) g.one();
                g.world(1).dead = true;
                g.at(1).core->drop_everything();
                int held = 0;
                for (int i = 0; i < 288; i++) g.one(), held += g.holds(1, gun);
                CHECK_MSG(held == 0, "%s, %.0f ms, %d frames: in his dead hand for %d frames", from_enemy ? "an enemy's" : "hers", way * 1e3, frames, held);
                g.order("he is dead");
            }
}

TEST(Death_WhatHangsOnHimGoesWithHisBody) {
    // His body falls, and he is in his tube for ten seconds. What he has on his shoulder and in his holster comes back with him. Until
    // then it does not hang in the air, and has no handle that somebody could take it by.
    Game g(3);
    const Soul rifle = g.lying(1, kGun), magazine = g.lying(1, kMagazine);
    for (Soul s : {rifle, magazine}) {
        REQUIRE(g.grab(1, s));
        g.step(0.3);
        REQUIRE(g.world(1).store(0, s == rifle ? 2 : 0));
    }
    g.order("he carries both");
    const auto seen = [&](int machine) {
        int n = 0;
        for (Soul s : {rifle, magazine}) n += g.world(machine).seen()[s].all() + g.world(machine).has_handle(g.entity(s));
        return n;
    };
    for (int i : {0, 2}) CHECK_EQ(seen(i), 4);
    for (int i : {0, 2}) g.world(i).no_body = {1};
    g.one();
    g.one();
    for (int i : {0, 2}) CHECK_MSG(seen(i) == 0, "%d of 4", seen(i));
    g.step(9);
    for (int i : {0, 2}) CHECK_EQ(seen(i), 0);
    for (int i : {0, 2}) g.world(i).no_body.clear();
    g.one();
    g.one();
    for (int i : {0, 2}) CHECK_MSG(seen(i) == 4, "%d of 4", seen(i));
    g.may_be_invisible = 10;
    g.order("he is back");
}

TEST(Holsters_ThingsTouchTheBodyOfAFriend) {
    // The nearest point of the thing to the axis of his body, as this machine shows both.
    const auto gap = [](Game& g, int viewer, int wearer, Soul s) {
        const Measures& m = *g.world(viewer).measures(kGun);
        Pose slot, body;
        REQUIRE(g.world(viewer).slot_pose(PeerId(wearer), 0, slot, body));
        const Pose at = relative(body, g.world(viewer).handle_pose(g.entity(s)));
        float best = 1e9f;
        for (int i = 0; i < 6 * 41 * 41; i++) {
            float e[3];
            const int face = i / (41 * 41);
            e[face / 2] = face & 1 ? 1.0f : -1.0f, e[(face / 2 + 1) % 3] = float(i / 41 % 41) / 20 - 1, e[(face / 2 + 2) % 3] = float(i % 41) / 20 - 1;
            const Vec3 p = at.point((m.middle + Vec3{e[0] * m.half.x, e[1] * m.half.y, e[2] * m.half.z}) * g.place(s).scale);
            best = std::min(best, std::hypot(p.x, p.z));
        }
        return best - 0.178f;
    };
    for (const int wearer : {0, 1}) {
        Game g(3);
        const Soul gun = g.lying(wearer, kGun);
        REQUIRE(g.grab(wearer, gun));
        for (int i = 0; i < 3; i++) g.world(i).sizes_known_at = 1e9;
        g.step(0.3);
        REQUIRE(g.world(wearer).store(0, 2));
        g.order("he has it in his holster");
        // Nobody knows yet how large it is: it hangs where its owner has it.
        Pose slot, body;
        const int viewer = 1 - wearer;
        REQUIRE(g.world(viewer).slot_pose(PeerId(wearer), 2, slot, body));
        CHECK(distance(g.world(viewer).handle_pose(g.entity(gun)).p, (slot * g.place(gun).pose).p) < 1e-3f);
        for (int i = 0; i < 3; i++) g.world(i).sizes_known_at = 0;
        g.one();
        // He turns, bends and walks: it goes with him.
        const auto stands = g.world(viewer).body;
        for (const Pose bent : {Pose{}, Pose{{0.4f, -0.3f, 0.2f}, axis_angle({0, 1, 0}, 2.0f)}, Pose{{0, -0.6f, 0.3f}, axis_angle({1, 0, 0}, 1.1f)}}) {
            for (int i = 0; i < 3; i++) g.world(i).body = [stands, bent, wearer](PeerId p) { return p == wearer ? stands(p) * bent : stands(p); };
            for (int i = 0; i < 40; i++) g.one();
            for (int i = 0; i < 3; i++) {
                if (i == wearer) continue;
                CHECK_MSG(gap(g, i, wearer, gun) > 0 && gap(g, i, wearer, gun) < 0.006f, "%.1f cm from his clothes", double(gap(g, i, wearer, gun)) * 100);
                // What is seen of the pocket has to go with it, and is told how far.
                REQUIRE(g.world(i).slot_pose(PeerId(wearer), 2, slot, body));
                const Vec3 from = (slot * g.place(gun).pose).p, moved = g.world(i).pocket_moved(g.entity(gun));
                CHECK_MSG(length(moved) > 0.01f && distance(from + body.q * moved, g.world(i).handle_pose(g.entity(gun)).p) < 1e-3f, "the pocket is moved by %.1f cm", double(length(moved)) * 100);
            }
        }
        // His own pocket is where it was, and that is what the others hear.
        CHECK(distance(g.place(gun).pose.p, g.world(wearer).where(g.thing(wearer, gun)).pose.p) < 1e-3f);
    }
}

TEST(Holsters_AHandKnowsThatItIsAPocket) {
    Game g(3);
    const Soul gun = g.lying(1, kGun);
    REQUIRE(g.grab(1, gun));
    g.order("anna holds it");
    CHECK_EQ(int(g.world(2).handle_in_a_pocket_of(g.entity(gun))), int(rep::kNoPeer));
    REQUIRE(g.world(1).store(0, 2));
    g.order("anna has put it away");
    for (int i : {0, 2}) CHECK_EQ(int(g.world(i).handle_in_a_pocket_of(g.entity(gun))), 1);
}

TEST(Holsters_NobodyRobsWhoIsAway) {
    Game g(3);
    const Soul gun = g.lying(1, kGun);
    REQUIRE(g.grab(1, gun));
    g.step(0.3);
    REQUIRE(g.world(1).store(0, 2));
    g.order("anna has a gun in the holster");
    // She takes her headset off. The gun is seen on her as before, and no hand finds it.
    for (int i : {0, 2}) g.world(i).away_ = {1};
    g.one();
    g.one();
    for (int i : {0, 2}) CHECK(!g.world(i).has_handle(g.entity(gun)) && g.world(i).ghost_shown(g.entity(gun)));
    CHECK(!g.reach(2, gun));
    g.step(2);
    CHECK_EQ(int(g.owner(gun)), 1);
    for (int i : {0, 2}) g.world(i).away_.clear();
    g.one();
    g.one();
    for (int i : {0, 2}) CHECK(g.world(i).has_handle(g.entity(gun)));
    // What somebody has in his hand is asked for, and who is away does not answer. Nothing to forbid there.
    g.order("she is back");
}

/// He comes out of a tube with a gun in his hand and another one at his hip. They are seen where he is seen, and nobody takes them.
TEST(Holsters_WhoComesOutOfATube) {
    Game g(3);
    const Soul at_his_hip = g.lying(1, kGun), in_his_hand = g.lying(1, kGun);
    REQUIRE(g.grab(1, at_his_hip));
    g.step(0.3);
    REQUIRE(g.world(1).store(0, 2));
    REQUIRE(g.grab(1, in_his_hand));
    g.step(1);
    g.order("he has both of them");
    const auto drawn = [&](int i, Soul s) { return g.world(i).ghost_at(g.entity(s)); };
    const Pose hand = drawn(0, in_his_hand), hip = drawn(0, at_his_hip);
    const Vec3 up{0.1f, 1.5f, 0};  // (he does not stand quite still)
    // At first nothing of him is there, and what hangs in the air below the tube is no gun without a hand.
    for (int i : {0, 2}) g.world(i).away_ = {1}, g.world(i).born_[1] = std::nullopt;
    g.one();
    g.one();
    for (int i : {0, 2}) CHECK(!g.world(i).ghost_shown(g.entity(in_his_hand)) && !g.world(i).has_handle(g.entity(in_his_hand)));
    for (int i : {0, 2}) g.world(i).born_[1] = up;
    g.one();
    g.one();
    for (int i : {0, 2}) {
        CHECK_MSG(distance(drawn(i, in_his_hand).p, hand.p + up) < 0.1f, "%.2f m beside it", distance(drawn(i, in_his_hand).p, hand.p + up));
        CHECK(distance(drawn(i, at_his_hip).p, hip.p) < 0.1f);  // that hangs on a body that is up there itself
        for (Soul s : {at_his_hip, in_his_hand}) CHECK(g.world(i).ghost_shown(g.entity(s)) && !g.world(i).has_handle(g.entity(s)));
    }
    CHECK(!g.reach(2, in_his_hand) && !g.reach(0, at_his_hip));
    for (int i : {0, 2}) g.world(i).away_.clear(), g.world(i).born_.clear();
    g.one();
    g.one();
    for (int i : {0, 2}) {
        CHECK(distance(drawn(i, in_his_hand).p, hand.p) < 0.1f);
        for (Soul s : {at_his_hip, in_his_hand}) CHECK(g.world(i).has_handle(g.entity(s)));
    }
    g.order("he stands");
}

/// Two friends reach into the same pocket, and in that moment he draws it himself, or he does not. A fourth one looks on. In a level and in the hub.
TEST(Holsters_OneOfThemGetsIt) {
    int won[4] = {};
    for (const int wearer : {0, 1})
        for (const bool he_draws : {false, true})
            for (int later = -4; later <= 4; later++) {
                Game g(4, {.hub = (later & 1) != 0});
                const Soul gun = g.lying(wearer, kGun);
                REQUIRE(g.grab(wearer, gun));
                g.step(0.3);
                REQUIRE(g.world(wearer).store(0, 2));
                g.order("it is in his holster");
                const int a = 1 - wearer, b = 2;
                const auto one = [&] { g.reach(a, gun); };
                const auto other = [&] {
                    g.reach(b, gun);
                    if (he_draws) g.world(wearer).draw(0, 2);
                };
                later < 0 ? other() : one();
                for (int i = 0; i < std::abs(later); i++) g.one();
                later < 0 ? one() : other();
                g.order("one of them has it");
                int has = 0;
                for (int i = 0; i < 4; i++)
                    if (g.holds(i, gun)) has++, won[i]++, CHECK_EQ(int(g.owner(gun)), i);
                CHECK_MSG(has == 1, "%d hands have it, %d frames later%s", has, later, he_draws ? ", and he draws" : "");
                // Whoever has it can put it away, and the next one takes it from him.
                for (int i = 0; i < 4; i++) {
                    if (!g.holds(i, gun)) continue;
                    REQUIRE(g.world(i).store(0, 2));
                    g.order("he has put it away");
                    REQUIRE(g.reach(3, gun) || i == 3);
                    break;
                }
                g.order("the fourth one has it");
                CHECK(g.holds(3, gun));
            }
    CHECK(won[0] > 0 && won[1] > 0 && won[2] > 0 && won[3] == 0);
}

TEST(Holsters_ItSoundsWhenSomethingIsTakenOutOfOne) {
    Game g(3);
    const Soul gun = g.lying(1, kGun);
    REQUIRE(g.grab(1, gun));
    g.order("anna has a gun");
    REQUIRE(g.reach(2, gun));
    g.order("ben has got it from her hand");
    CHECK(g.holds(2, gun) && g.world(2).out_of_holsters.empty());
    REQUIRE(g.world(2).store(0, 2));
    g.order("ben has put it away");
    REQUIRE(g.reach(0, gun));
    g.order("the host has taken it out of his holster");
    CHECK(g.holds(0, gun));
    CHECK(g.world(0).out_of_holsters == std::vector<Soul>{gun});
    for (int i : {1, 2}) CHECK(g.world(i).out_of_holsters.empty());
    g.world(0).release(0);
    g.order("it lies there");
    REQUIRE(g.grab(1, gun));
    g.order("anna picks it up");
    CHECK(g.world(1).out_of_holsters.empty());
}

TEST(Leaving_WhatHeHadStays) {
    Game g(3);
    const Soul gun = g.lying(1, kGun), magazine = g.lying(1, kMagazine);
    REQUIRE(g.grab(1, gun));
    g.step(0.2);
    REQUIRE(g.world(1).store(0, 2) && g.grab(1, magazine));
    g.order("anna has a gun in the holster and a magazine in the hand");
    REQUIRE(g.until(2, [&] { return g.at(1).say_goodbye(); }));
    g.at(1).leave();
    g.order("anna has gone");
    CHECK_EQ(int(g.owner(gun)), 0);
    CHECK_EQ(int(g.owner(magazine)), 0);
}

TEST(Leaving_InTheHubEverybodyKeepsHisThings) {
    Game g(3, {.hub = true});
    const Soul gun = g.lying(1, kGun), lent = g.lying(1, kMagazine);
    REQUIRE(g.grab(1, gun) && g.grab(2, lent));
    g.order("anna has her gun, ben has her magazine");
    REQUIRE(g.until(2, [&] { return g.at(1).say_goodbye(); }));
    CHECK(g.holds(1, gun));
    g.at(1).leave();
    CHECK(g.world(1).find_soul(gun) != nullptr);
    CHECK(g.world(1).find_soul(lent) == nullptr);
    g.ledger.fate[gun] = Ledger::Fate::Open;
    for (auto& [id, o] : g.world(1).objects())
        for (Soul s : {o->soul}) g.ledger.fate[s] = Ledger::Fate::Open;
    std::map<Soul, int> with_her;
    g.world(1).souls(with_her);
    for (auto& [s, n] : with_her) g.ledger.fate[s] = Ledger::Fate::Open;
    g.order("anna has gone");
    CHECK_EQ(g.entity(gun), EntityId(0));
    CHECK(g.holds(2, lent));
}

TEST(Leaving_WithoutAWord) {
    for (bool hub : {false, true}) {
        Game g(3, {.hub = hub});
        const Soul gun = g.lying(1, kGun), magazine = g.lying(1, kMagazine);
        REQUIRE(g.grab(1, gun) && g.grab(1, magazine, 1));
        g.order("anna holds both");
        g.at(1).vanish();
        g.order("she is gone");
        CHECK_EQ(g.entity(gun) != 0, !hub);
        CHECK_EQ(g.entity(magazine) != 0, !hub);
    }
}

// ---- the one card on which the way out hangs

namespace {
/// Anna has it in the bag on her back: with the bag, as it lay there, or it has gone into her own.
struct Carried : Game {
    Soul bag = 0, card = 0, knife = 0;
    explicit Carried(bool with_the_bag, Rules rules = {}, const std::source_location& test = std::source_location::current()) : Game(3, level(rules), test) {
        bag = lying(with_the_bag ? 0 : 1, kBag), card = lying(0, kCard), knife = lying(0, kJunk);
        if (!with_the_bag) wears(1);
        const int who = with_the_bag ? 0 : 1;
        for (Soul s : {knife, card}) into_the_bag(who, s);
        if (with_the_bag) wears(1);
        CHECK(world(1).find_soul(card)->inside == thing(1, bag) && world(1).find_soul(bag)->worn);
    }
    static Rules level(Rules r) {
        r.loose = 2, r.enemies = 0;
        return r;
    }
    void into_the_bag(int who, Soul s) {
        REQUIRE(holds(who, s) || grab(who, s));
        step(0.4);
        REQUIRE(world(who).put_in_bag(0, thing(who, bag)));
        order("one more thing in the bag");
    }
    void wears(int who) {
        REQUIRE(holds(who, bag) || grab(who, bag));
        step(0.4);
        REQUIRE(world(who).wear(0));
        order("the bag is on somebody's back");
    }
    /// Anna is somewhere else now, and stays there.
    void goes_to(Vec3 at) {
        world(1).body = [at, before = world(1).body](PeerId p) { return p == 1 ? Pose{at, {}} : before(p); };
    }
    bool kept() { return place(card).kind == Place::Kind::Kept; }
    /// How many of them this machine has: things of its own, and what stands or lies here for others.
    int cards(int machine) {
        int n = 0;
        for (auto& [t, o] : world(machine).objects()) n += !o->doomed && o->soul == card && o->stand != Object::Stand::Parked;
        return n;
    }
    /// The one of the host lies there, and everybody sees it.
    void one_lies_there(const char* when, Vec3 where) {
        const Object* o = world(0).find_soul(card);
        REQUIRE_MSG(o != nullptr, "%s: the card is gone with her", when);
        CHECK_MSG(o->stand == Object::Stand::Live && !o->inside && !o->marked, "%s: %s", when, world(0).describe(o->id).c_str());
        const float off = distance({o->pose.p.x, 0, o->pose.p.z}, {where.x, 0, where.z});
        CHECK_MSG(off < 1, "%s: it lies %.2f m from where she stood", when, double(off));
        CHECK_MSG(cards(0) == 1, "%s: the host has %d", when, cards(0));
    }
};
}  // namespace

TEST(Kept_TheCardIsThereWhenItsCarrierGoes) {
    enum class Goes { Leaves, Vanishes, TheHostEndsIt };
    for (const bool with_the_bag : {true, false})
        for (const Goes goes : {Goes::Leaves, Goes::Vanishes, Goes::TheHostEndsIt}) {
            Carried g(with_the_bag);
            CHECK(g.kept());
            CHECK_EQ(g.entity(g.bag), EntityId(0));
            CHECK_EQ(g.entity(g.knife), EntityId(0));
            g.step(2.5);  // she goes on
            const Vec3 stood = g.world(1).body(1).p;
            if (goes == Goes::Leaves) {
                REQUIRE(g.until(2, [&] { return g.at(1).say_goodbye(); }));
                CHECK_EQ(g.world(1).find_soul(g.card)->inside, Thing(0));
                g.at(1).leave();
            } else if (goes == Goes::Vanishes) {
                g.at(1).vanish();
            } else {
                g.host().core->session_ended(true);
                g.host().registry.reset();
                g.one_lies_there("the host plays on alone", stood);
                continue;
            }
            g.order("she is gone");
            g.one_lies_there(goes == Goes::Leaves ? "she has left" : "she has vanished", stood);
            CHECK(!g.world(0).find_soul(g.knife));  // what is not the way out is hers
            CHECK(g.place(g.card).kind == Place::Kind::Free && g.cards(2) == 1);
        }
}

/// She is out until the next level: her card lies where she is, for everybody, wherever she has had it, and nothing else does. The cards of the host the same.
TEST(Cards_LieWhereHeDied) {
    for (const bool with_the_bag : {true, false}) {
        Carried g(with_the_bag);
        g.step(1);
        const Vec3 stood = g.world(1).body(1).p;
        g.at(1).core->drop_everything();
        g.at(1).core->leave_cards();
        g.order("she is out");
        g.step(1);
        // It is still hers, and lies there for everybody.
        const Object* o = g.world(0).find_soul(g.card);
        REQUIRE(o != nullptr);
        CHECK_MSG(!o->inside && o->stand != Object::Stand::Parked && distance({o->pose.p.x, 0, o->pose.p.z}, {stood.x, 0, stood.z}) < 1 && g.cards(0) == 1, "%s", g.world(0).describe(o->id).c_str());
        CHECK(g.place(g.card).kind == Place::Kind::Free && g.cards(1) == 1 && g.cards(2) == 1);
        CHECK(g.world(1).find_soul(g.bag)->worn && g.world(1).find_soul(g.knife)->inside == g.thing(1, g.bag));  // that is hers
        CHECK_EQ(g.entity(g.bag), EntityId(0));
        // Somebody takes it, and it is his.
        REQUIRE(g.grab(2, g.card));
        g.order("he has her card");
        CHECK(g.holds(2, g.card));
    }
    // In his hand, in a holster, and in a pouch that hangs in one. The host has them.
    for (const int where : {0, 1, 2}) {
        Game g(2, Carried::level({}));
        g.world(0).pouches = true;
        const Soul card = g.lying(0, kCard), pouch = g.lying(0, kBag), gun = g.lying(0, kGun);
        REQUIRE(g.grab(0, gun, 1));
        g.step(0.4);
        REQUIRE(g.world(0).store(1, 1));
        if (where == 2) {
            REQUIRE(g.grab(0, card));
            g.step(0.4);
            REQUIRE(g.world(0).put_in_bag(0, g.thing(0, pouch)));
            g.order("in the pouch");
            REQUIRE(g.grab(0, pouch));
            g.step(0.4);
            REQUIRE(g.world(0).store(0, 0));
        } else {
            REQUIRE(g.grab(0, card));
            g.step(0.4);
            if (where == 1) REQUIRE(g.world(0).store(0, 0));
        }
        g.order("he has it");
        g.host().core->drop_everything();
        g.host().core->leave_cards();
        g.order("he is out");
        CHECK_MSG(g.place(card).kind == Place::Kind::Free, "%d: it is not in the open", where);
        const Object* o = g.world(0).find_soul(card);
        CHECK(o && !o->inside && o->stand == Object::Stand::Live);
        CHECK_EQ(int(g.place(gun).kind), int(Place::Kind::Slot));  // his gun stays in its holster
        if (where == 2) CHECK_EQ(int(g.place(pouch).kind), int(Place::Kind::Slot));
        REQUIRE(g.grab(1, card));
        g.order("she has it");
        CHECK(g.holds(1, card));
    }
}

/// What he has locked to a holster comes back to him, wherever it is: with a card in it, that would be with a dead man for the rest of the level.
TEST(Cards_OutOfWhatIsLockedToHim) {
    for (const bool out_of_its_holster : {false, true}) {
        Game g(2, Carried::level({}));
        g.world(0).pouches = true;
        const Soul card = g.lying(0, kCard), pouch = g.lying(0, kBag);
        REQUIRE(g.grab(0, card));
        g.step(0.4);
        REQUIRE(g.world(0).put_in_bag(0, g.thing(0, pouch)));
        g.order("in the pouch");
        REQUIRE(g.grab(0, pouch));
        g.step(0.4);
        REQUIRE(g.world(0).store(0, 0) && g.world(0).lock(0));
        g.order("locked");
        if (out_of_its_holster) {
            REQUIRE(g.world(0).draw(0, 0));
            g.step(0.4);
        }
        g.host().core->drop_everything();
        g.host().core->leave_cards();
        g.step(3);
        g.order("he is out");
        CHECK(g.place(card).kind == Place::Kind::Free && !g.world(0).find_soul(card)->inside);
        CHECK_EQ(int(g.place(pouch).kind), int(Place::Kind::Slot));
    }
}

/// The card itself is locked to a holster of his: it is in there, in his hand, or has just fallen and is about to fly home. It stays down, and who takes it has it.
TEST(Cards_ALockedOneFallsToo) {
    for (const int who : {0, 1})
        for (const char* where : {"in its holster", "in his hand", "on its way home"}) {
            Game g(2, Carried::level({}));
            World& w = g.world(who);
            w.pouches = true;
            const Soul card = g.lying(0, kCard);
            REQUIRE(g.grab(who, card));
            g.step(0.6);
            REQUIRE(w.store(0, 0) && w.lock(0));
            g.order("locked");
            if (where != std::string("in its holster")) {
                REQUIRE(w.draw(0, 0));
                g.step(0.4);
                if (where != std::string("in his hand")) w.release(0), g.step(0.1);
            }
            g.at(who).core->drop_everything();
            g.at(who).core->leave_cards();
            g.step(5);
            g.order("he is out");
            CHECK_MSG(g.place(card).kind == Place::Kind::Free, "%d, %s: it is not in the open", who, where);
            REQUIRE(g.grab(1 - who, card));
            g.step(6);
            CHECK_MSG(g.holds(1 - who, card), "%d, %s: it does not stay with who has taken it", who, where);
        }
}

/// What a dead player gets first: he may stand beside anybody who lives.
TEST(Cards_WhoWatchesGetsWhatIsNearSomebody) {
    Game g(3, Carried::level({}));
    const Soul near = g.lying(0, kJunk), far = g.lying(0, kJunk);
    g.step(1);
    World& w = g.world(0);
    w.body = [](PeerId p) { return Pose{{float(p) * 100, 0, 0}, {}}; };
    w.objects().at(g.thing(0, near))->pose.p = {101, 0, 0};  // beside the first guest
    w.objects().at(g.thing(0, far))->pose.p = {150, 0, 0};
    const auto weight = [&](Soul s, PeerId receiver) { return g.host().core->priority(*g.host().registry->find(g.entity(s)), receiver); };
    CHECK(weight(near, 2) < 0.1f);  // the second one lives, and is far away
    w.no_body = {2};
    CHECK_MSG(weight(near, 2) > 0.5f && weight(near, 2) > 2 * weight(far, 2), "%.3f, and %.3f far away from everybody", weight(near, 2), weight(far, 2));
}

TEST(Kept_ItLiesWhereSheWasLastOnHerFeet) {
    // She dies far from where she has put the bag on, and is in her tube, somewhere behind a ceiling, when her network goes.
    Carried g(true);
    g.goes_to({30, 0, 5});
    g.step(1);
    for (int i = 0; i < 3; i++) g.world(i).no_body = {1};
    g.at(1).core->drop_everything();
    g.goes_to({0, 90, 0});
    g.step(3);
    g.at(1).vanish();
    g.step(1);
    g.one_lies_there("she is gone", {30, 0, 5});
}

TEST(Kept_FromTheFirstMomentOn) {
    // The bag lies there. She puts it on, and whenever she goes after that, asked for or not, the card is there.
    int in_the_bag = 0, alone = 0;
    for (const bool leaves : {false, true})
        for (int wait = 0; wait < 40; wait += wait < 24 ? 1 : 4) {
            Carried g(true);
            REQUIRE(g.world(1).take_off(0, kBag));
            g.step(0.3);
            g.world(1).release(0);
            g.order("the bag lies there again");
            CHECK_EQ(g.entity(g.card), EntityId(0));
            g.step(0.04 * (wait % 7));  // what is in a bag is looked at only now and then
            REQUIRE(g.grab(1, g.bag));
            g.one();
            REQUIRE(g.world(1).wear(0));
            for (int i = 0; i < wait; i++) g.one();
            if (leaves) {
                const double asked = g.now;
                REQUIRE(g.until(3.5, [&] { return g.at(1).say_goodbye(); }));
                CHECK_MSG(g.now - asked < 1, "%d frames: it takes her %.1f s to leave", wait, g.now - asked);
                g.at(1).leave();
            } else {
                g.at(1).vanish();
            }
            g.order("she is gone");
            const Object* o = g.world(0).find_soul(g.card);
            REQUIRE_MSG(o != nullptr, "%s after %d frames: the card is gone with her", leaves ? "she leaves" : "she vanishes", wait);
            (o->inside ? in_the_bag : alone)++;
        }
    CHECK_MSG(in_the_bag > 3 && alone > 3, "in the bag %d times, alone %d times", in_the_bag, alone);
}

TEST(Kept_OutOfTheBagAgain) {
    Carried g(false);
    const EntityId id = g.entity(g.card);
    World &anna = g.world(1), &ben = g.world(2);
    const auto takes_it = [&](World& w, int who) {
        const auto& all = w.find_soul(g.bag)->stored;
        size_t which = 0;
        while (w.find(all[which])->soul != g.card) which++;
        REQUIRE(w.take_from_bag(0, g.thing(who, g.bag), which));
    };
    // With her hand: everybody sees it in there, and has seen nothing before.
    takes_it(anna, 1);
    g.order("it is in her hand");
    CHECK(g.holds(1, g.card) && g.place(g.card).kind == Place::Kind::Hand);
    CHECK_EQ(g.entity(g.card), id);
    g.into_the_bag(1, g.card);
    CHECK(g.kept() && g.entity(g.card) == id);
    // With the bag, which is a bag like any other then, and has it in it for everybody.
    REQUIRE(anna.take_off(0, kBag));
    g.order("the bag is in her hand");
    CHECK_EQ(g.entity(g.card), EntityId(0));
    anna.release(0);
    g.order("the bag lies there");
    CHECK_EQ(g.world(0).find_soul(g.bag)->stored.size(), size_t(2));
    takes_it(ben, 2);
    g.order("ben has it");
    CHECK(g.holds(2, g.card));
    // Ben puts it into her bag and the bag on his back; and then she goes, who has nothing of it any more.
    g.into_the_bag(2, g.card);
    g.wears(2);
    CHECK(g.kept() && int(g.owner(g.card)) == 2);
    g.at(1).vanish();
    g.order("anna is gone");
    CHECK(g.kept() && int(g.owner(g.card)) == 2 && g.cards(0) == 0);
}

TEST(Kept_InTheMomentInWhichSheIsGivenUp) {
    // She takes it out, or uses it up, or takes the bag off, and has vanished some frames later, or before anybody has heard of it. What
    // the host knows is what counts, and for all who are still there it is the same.
    enum class Does { TakesItOut, UsesItUp, TakesTheBagOff };
    for (const Does does : {Does::TakesItOut, Does::UsesItUp, Does::TakesTheBagOff})
        for (int wait = 0; wait < 14; wait++) {
            Carried g(true);
            World& anna = g.world(1);
            if (does == Does::TakesItOut) REQUIRE(anna.take_from_bag(0, g.thing(1, g.bag), 1) && g.holds(1, g.card));
            if (does == Does::UsesItUp) anna.use_up(g.thing(1, g.card), "used up");
            if (does == Does::TakesTheBagOff) REQUIRE(anna.take_off(0, kBag));
            for (int i = 0; i < wait; i++) g.one();
            g.at(1).vanish();
            g.order("she is gone");
            int there[3] = {};
            for (int i : {0, 2}) there[i] = g.world(i).find_soul(g.card) != nullptr;
            CHECK_EQ(there[0], there[2]);
            if (does == Does::UsesItUp) CHECK_EQ(there[0], int(wait < 3));
            else CHECK_MSG(there[0], "%d frames after she has taken %s: it is gone", wait, does == Does::TakesItOut ? "it out" : "the bag off");
            CHECK(!g.kept());
        }
}

TEST(Kept_WhoComesBackBringsHisOwn) {
    // Better twice than lost. The one of the host stays an ordinary thing, and hers is in her bag as before.
    for (const bool leaves : {false, true}) {
        Carried g(true);
        if (leaves) {
            REQUIRE(g.until(2, [&] { return g.at(1).say_goodbye(); }));
            g.at(1).leave();
        } else {
            g.at(1).vanish();
        }
        g.order("she is gone");
        g.at(1).come_back();
        REQUIRE(g.until(10, [&] { return g.everybody_in(); }));
        g.order("she is back");
        CHECK_EQ(g.cards(0), 1);
        const Object* hers = nullptr;
        for (auto& [t, o] : g.world(1).objects())
            if (o->soul == g.card && o->inside) hers = o.get();
        CHECK_EQ(hers != nullptr, !leaves);
        if (!hers) continue;
        const rep::Entity* e = g.host().registry->find(g.at(1).entity(hers->id));
        Place p;
        CHECK(e && read(e->state(game::item_state::kPlace), p) && p.kind == Place::Kind::Kept && int(e->owner) == 1);
        g.at(1).vanish();
        g.order("and gone again");
        CHECK_EQ(g.cards(0), 2);
    }
}

TEST(Kept_OnlyByAGuestInALevel) {
    // In the hub everybody has what is his in his own stash, and with the host the session ends.
    {
        Carried g(true, {.hub = true});
        CHECK_EQ(g.entity(g.card), EntityId(0));
        g.at(1).vanish();
        g.order("she is gone");
        CHECK_EQ(g.cards(0), 0);
    }
    Carried g(true);
    REQUIRE(g.world(1).take_off(0, kBag));
    g.step(0.3);
    g.world(1).release(0);
    g.order("the bag lies there");
    g.wears(0);
    CHECK_EQ(g.entity(g.card), EntityId(0));
}

TEST(Kept_AFriendAsksForItTooLate) {
    // Ben grips the card in her hand, and she puts it into her bag before she has heard of that. Out of there he gets nothing.
    for (int wait = 0; wait < 6; wait++) {
        Carried g(false);
        REQUIRE(g.world(1).take_from_bag(0, g.thing(1, g.bag), 1) && g.holds(1, g.card));
        g.order("it is in her hand");
        REQUIRE(g.reach(2, g.card));
        for (int i = 0; i < wait; i++) g.one();
        REQUIRE(g.world(1).put_in_bag(0, g.thing(1, g.bag)));
        g.order("it is in her bag");
        CHECK(g.kept() && int(g.owner(g.card)) == 1 && !g.holds(2, g.card) && !g.world(2).handle(0));
    }
}

TEST(Kept_WhileTheFeatureIsOffSomewhere) {
    // At hers, at the host's, or at both, for some seconds; and then she goes, in the middle of that or after it.
    for (const int where : {1, 2, 3})
        for (const bool in_the_middle : {false, true}) {
            Carried g(true);
            const Vec3 stood{-20, 0, 12};
            g.goes_to(stood);
            g.step(1);
            for (int m : {0, 1})
                if (where >> (1 - m) & 1) g.at(m).switch_off();
            g.step(2);
            if (in_the_middle) g.at(1).vanish();
            g.step(1);
            for (int m : {0, 1})
                if (g.at(m).there()) g.at(m).switch_on();
            g.order("all are on again");
            if (!in_the_middle) {
                CHECK(g.kept());
                g.at(1).vanish();
                g.order("she is gone");
            }
            g.one_lies_there(testing::format("off at %d, and she has vanished %s", where, in_the_middle ? "in the middle of it" : "later").c_str(), stood);
        }
}

namespace {
/// How often each of them has it, in the next scene.
std::vector<int> in_the_next_scene(Game& g, Soul s, const std::function<void()>& on_the_way = {}) {
    g.change_scene();
    const auto world = g.host().registry->world();
    REQUIRE(g.until(12, [&] {
        if (on_the_way) on_the_way();
        bool all = g.everybody_in();
        for (auto& m : g.machines) all &= !m || m->registry->world() == world;
        return all;
    }));
    g.order("in the next scene");
    std::vector<int> has;
    for (int m = 0; m < g.rules.players; m++) {
        std::map<Soul, int> all;
        g.world(m).souls(all);
        has.push_back(all.count(s) ? all[s] : 0);
    }
    return has;
}
int sum(const std::vector<int>& of) {
    int n = 0;
    for (int one : of) n += one;
    return n;
}
std::string told(const std::vector<int>& of) {
    std::string all;
    for (int one : of) all += " " + std::to_string(one);
    return all;
}
}  // namespace

TEST(World_TheHostGoesToAnotherScene) {
    for (u64 seed = 1; seed < 13; seed++) {
        Game g(3, {.seed = seed, .hub = seed % 2 == 0});
        const Soul gun = g.lying(1, kGun), other = g.lying(2, kGun), shared = g.lying(0, kMagazine), given = g.lying(0, kJunk);
        REQUIRE(g.grab(1, gun) && g.grab(2, other) && g.grab(0, given));
        g.step(0.4);
        // Claims and gifts are under way in the moment in which the world ends.
        g.grab(1, shared, 1);
        if (seed % 3) g.grab(2, shared, 1);
        g.reach(2, given, seed % 3 ? 0 : 1);
        g.step(double(seed) * 0.013);
        g.change_scene();
        REQUIRE(g.until(12, [&] {
            return g.everybody_in() && g.at(1).registry->world() == g.host().registry->world() && g.at(2).registry->world() == g.host().registry->world();
        }));
        g.order("in the next scene");
        CHECK(g.world(1).find_soul(gun) != nullptr);
    }
}

TEST(Clear_TheHostsResultCounts) {
    Game g(3);
    const Soul a = g.lying(1, kMagazine), b = g.lying(2, kMagazine), held = g.lying(1, kMagazine), shoulder = g.lying(0, kMagazine), gun = g.lying(0, kGun);
    REQUIRE(g.grab(1, held) && g.grab(0, shoulder));
    g.step(0.3);
    REQUIRE(g.world(0).store(0, 0));
    g.order("some are held");
    g.at(2).core->clear(Clear::AllMagazines);
    g.order("ben has pressed the button");
    CHECK_EQ(g.entity(a), EntityId(0));
    CHECK_EQ(g.entity(b), EntityId(0));
    CHECK(g.entity(held) != 0);
    CHECK(g.entity(shoulder) != 0);
    CHECK(g.entity(gun) != 0);
}

TEST(Clear_ManyThingsAtOnce) {
    // The host loads a saved scene. The game destroys all that lies there loose, whoever it belongs to, and puts out the new things
    // a frame later. What the guests have in their hands stays. The frame in which that happens takes its time. The same when a
    // guest presses the button for it.
    for (const bool a_guest : {false, true})
        for (const double slow : {1.0 / 72, 0.3}) {
            Game g(3, {.loose = 0, .keyed = 0, .enemies = 0});
            std::vector<Soul> lies, of_guests;
            for (int i = 0; i < 40; i++) {
                const int whose = i % 3;
                lies.push_back(g.world(whose).find(g.make(whose, i % 5 == 0 ? kBag : kMagazine))->soul);
                if (whose) of_guests.push_back(lies.back());
            }
            const Soul held = g.lying(1, kGun);
            REQUIRE(g.grab(1, held));
            g.order("she has a gun in her hand");
            if (a_guest) {
                g.at(2).core->clear(Clear::Everything);
                REQUIRE(g.until(1, [&] { return !g.world(0).clears.empty(); }));
            } else {
                g.world(0).clear(Clear::Everything);
                g.host().core->cleared();
            }
            g.rules.frame = slow;
            g.one();
            g.rules.frame = 1.0 / 72;
            const Soul fresh = g.world(0).find(g.make(0, kGun))->soul;
            g.one();
            for (Soul s : of_guests) CHECK_MSG(!g.entity(s), "%.2f s: #%u (%s) is still there", slow, s, g.ledger.story[s].c_str());
            g.order("the scene is put out");
            for (int i = 0; i < 3; i++) {
                CHECK(g.world(i).find_soul(fresh) != nullptr);
                for (Soul s : lies) CHECK(!g.world(i).find_soul(s));
            }
            CHECK(g.entity(held) && g.entity(fresh));
        }
}

TEST(Trouble_WhatCannotBeBuiltIsTriedAgain) {
    Game g(2);
    g.world(1).mischief.slowest_build = 8;
    g.world(1).mischief.build_fails = 1;
    const Soul s = [&] {
        const Thing t = g.make(0, kMagazine);
        return g.world(0).find(t)->soul;
    }();
    g.step(6);
    CHECK(g.at(1).core->troubles().build_failed >= 3);
    // After three tries it is made from its definition: something is better than nothing.
    CHECK(g.world(1).find_soul(s) != nullptr);
}

TEST(Trouble_JoinedToSomethingBeforeItIsWhole) {
    // Two magazines are clipped together, and on her machine that cannot be built: there is only one of them, made from its definition. She takes it and clips it to
    // one of her own as soon as it is hers. The one that she has never seen is hers as well, and it is there, too.
    Game g(2, {.loose = 0, .keyed = 0, .enemies = 0});
    g.may_be_invisible = 8;
    const Soul first = g.lying(0, kMagazine), second = g.lying(0, kMagazine), own = g.lying(1, kMagazine);
    REQUIRE(g.grab(0, second));
    g.step(0.5);
    REQUIRE(g.world(0).join(0, g.thing(0, first)));
    g.world(0).release(0);
    g.order("two are one");
    World& she = g.world(1);
    she.mischief.build_fails = 1;
    she.use_up(g.thing(1, first), "a pit that only this machine has");
    g.step(6);
    REQUIRE((she.find_soul(first) != nullptr) != (she.find_soul(second) != nullptr));
    const Soul there = she.find_soul(first) ? first : second;
    she.mischief.build_fails = 0;
    const auto hers = [&] {
        int n = 0;
        for (auto& [t, o] : she.objects()) n += o->def == kMagazine && o->stand == Object::Stand::Live;
        return n;
    };
    const int before = hers();
    REQUIRE(g.grab(1, own));
    REQUIRE(g.until(3, [&] { return she.join(0, g.thing(1, there)); }));
    she.release(0);
    g.order("all of it is hers");
    CHECK_EQ(hers(), before + 2);
}

TEST(Trouble_AnObjectOnRailsDisappears) {
    Game g(2);
    const Soul s = g.lying(0, kGun);
    g.may_be_invisible = 1.7;
    g.world(1).use_up(g.thing(1, s), "a pit that only this machine has");
    g.step(0.5);
    CHECK_EQ(g.thing(1, s), Thing(0));
    g.order("it is made again");
    CHECK(g.thing(1, s) != 0);
}

TEST(Trouble_WhatIsTooLargeStopsNobody) {
    // It cannot be sent. The host's world opens all the same, and nobody writes it down again and again.
    Rules rules;
    rules.players = 2;
    rules.loose = 30;
    rules.enemies = 0;
    rules.way.latency = 0.04;
    rules.mischief.monster = kSight;
    Party g(rules);
    REQUIRE(g.until(20, [&] { return g.everybody_in(); }));
    g.run(4);
    World& w = *g.host().world;
    Thing monster = 0;
    for (auto& [id, o] : w.objects())
        if (o->def == kSight && !o->inside) monster = id;
    REQUIRE(monster != 0);
    CHECK_EQ(g.host().core->entity_of(monster), EntityId(0));
    CHECK(g.host().core->is_item(monster) && g.host().core->mine(monster) && g.host().core->secure(monster));
    CHECK(w.grab(0, monster));
    g.run(1);
    CHECK(w.holds(0));  // it is as good as any other for the one who has it
    // One that is sent, and becomes too large by what is put into it.
    World& hers = *g.at(1).world;
    for (int h = 0; h < 2; h++) hers.release(h);
    const Thing bag = g.make(1, kBag);
    g.run(1);
    const Thing sight = g.make(1, kSight);
    g.run(4);
    REQUIRE(g.at(1).core->entity_of(bag) != 0 && g.at(1).core->entity_of(sight) == 0);
    REQUIRE(hers.grab(1, sight));
    g.run(0.3);
    REQUIRE(hers.put_in_bag(1, bag));
    const u32 unwritten = g.at(1).core->troubles().unwritten;
    const int saves = hers.saves;
    g.run(5);
    CHECK_MSG(hers.saves - saves < 20, "written down %d times in 5 seconds", hers.saves - saves);
    CHECK(g.at(1).core->troubles().unwritten > unwritten);
    CHECK_MSG(g.ok(), "%s", g.report().c_str());
}

TEST(Trouble_ManyAtOnceComeOneAfterTheOther) {
    // The registry takes ten new things per second. The world opens later, and everything is there.
    Game g(2, {.loose = 60, .keyed = 0, .enemies = 0, .spawns_per_second = 10});
    size_t items = 0;
    g.host().registry->each(game::kItem, [&](rep::Entity&) { items++; });
    CHECK_EQ(items, size_t(60 + 2));
}

TEST(Session_TheHostStops) {
    Game g(2);
    const Soul hers = g.lying(1, kGun), his = g.lying(0, kMagazine);
    REQUIRE(g.grab(1, hers));
    g.order("anna holds her gun");
    g.at(1).core->session_ended(true);
    g.at(1).registry.reset();
    CHECK(g.world(1).find_soul(hers) != nullptr);
    CHECK(g.world(1).find_soul(his) == nullptr);
    CHECK(g.at(1).core->mine(g.thing(1, hers)));
    g.host().core->session_ended(true);
    g.host().registry.reset();
    CHECK(g.world(0).find_soul(his) != nullptr);
    CHECK(g.world(0).find_soul(his)->stand == Object::Stand::Live);
}

TEST(Session_WhoKeepsWhat) {
    // The host ends it, and everybody goes on alone where he stands. What is his stays his; what the scene itself has placed stands
    // in everybody's own. What the friends have brought into the host's level is his from now on. Not in the hub: there it has come
    // out of their stashes, and they have it.
    for (const bool hub : {false, true}) {
        Game g(3, {.hub = hub, .loose = 0, .keyed = 2, .enemies = 0});
        const Soul own = g.lying(0, kJunk), brought = g.lying(1, kJunk), in_her_hand = g.lying(1, kGun), lent = g.lying(0, kMagazine);
        const Soul untouched = g.key_souls.at(g.key(0)), carried = g.key_souls.at(g.key(1));
        // Of these two the host has never had an object: ben has taken them out of his own bag, and one of them is in his holster now.
        const Soul out_of_his_bag = g.world(2).find(g.make(2, kSight))->soul, holstered = g.world(2).find(g.make(2, kMagazine))->soul;
        REQUIRE(g.grab(2, holstered));
        g.step(0.5);
        REQUIRE(g.world(2).store(0, 0) && g.grab(2, out_of_his_bag));
        REQUIRE(g.grab(1, lent));
        g.step(0.5);
        g.world(1).release(0);
        g.order("anna has put down what he has lent her");
        REQUIRE(g.grab(1, in_her_hand, 0) && g.grab(1, carried, 1));
        g.order("she has something in each hand");
        const auto has = [&](int machine, Soul s) {
            const Object* o = g.world(machine).find_soul(s);
            return o && o->stand == Object::Stand::Live && !o->marked && g.at(machine).core->mine(o->id);
        };
        const auto exists = [&](int machine, Soul s) { return g.world(machine).find_soul(s) != nullptr; };
        for (int i = 0; i < 3; i++) {
            g.at(i).core->session_ended(true);
            g.at(i).registry.reset();
        }
        const char* where = hub ? "in the hub" : "in a level";
        for (Soul s : {own, untouched, carried}) CHECK_MSG(has(0, s), "%s the host has lost #%u", where, s);
        for (Soul s : {brought, in_her_hand, lent, out_of_his_bag, holstered}) CHECK_MSG(hub ? !exists(0, s) : has(0, s), "%s: #%u (%s)", where, s, exists(0, s) ? "is there" : "is gone");
        for (Soul s : {brought, in_her_hand, lent, untouched, carried}) CHECK_MSG(has(1, s), "%s anna has lost #%u", where, s);
        CHECK(!exists(1, own));
        for (Soul s : {untouched, carried, out_of_his_bag, holstered}) CHECK_MSG(has(2, s), "%s ben has lost #%u", where, s);
        for (Soul s : {own, brought, in_her_hand, lent}) CHECK(!exists(2, s));
        CHECK(g.world(1).holds(0) && g.world(1).holds(1));
        for (int i = 0; i < 3; i++) CHECK_MSG(g.world(i).crimes.empty(), "%s", g.world(i).crimes[0].c_str());
    }
}

TEST(Session_WhatWasJoinedAMomentAgoStaysToo) {
    // She pushes a magazine into the gun in her other hand, and before the others have heard more of that than that they are one thing
    // now, the host ends it.
    for (int wait = 0; wait < 30; wait++) {
        Game g(2, {.loose = 0, .keyed = 0, .enemies = 0});
        const Soul gun = g.lying(1, kGun), magazine = g.lying(1, kMagazine);
        REQUIRE(g.grab(1, gun, 0) && g.grab(1, magazine, 1));
        g.order("one in each hand");
        REQUIRE(g.world(1).join(1, g.thing(1, gun)));
        for (int i = 0; i < wait; i++) g.one();
        g.host().core->session_ended(true);
        g.host().registry.reset();
        for (Soul s : {gun, magazine}) {
            const Object* o = g.world(0).find_soul(s);
            CHECK_MSG(o && o->stand == Object::Stand::Live, "%d frames later the %s is gone", wait, s == gun ? "gun" : "magazine");
        }
    }
}

TEST(Session_WhatSheHasPutAwayIsHers) {
    // She takes a round out of a magazine, puts the magazine down and the round into the bag on her back. The host has heard all of it, but he has
    // not made the magazine anew yet: what lies there has that round in it still. When he ends the session now it is not his, and nobody misses it.
    Game g(2, {.loose = 0, .keyed = 0, .enemies = 0});
    World &host = g.world(0), &anna = g.world(1);
    const Soul magazine = g.lying(1, kMagazine), bag = g.lying(1, kBag);
    REQUIRE(g.grab(1, bag) && anna.wear(0));
    host.mischief.ghost_fails = 1;
    REQUIRE(g.grab(1, magazine, 1));
    g.order("she has the bag on her back and the magazine in her hand");
    host.mischief.slowest_build = 1000000;
    const Soul round = anna.find_soul(magazine)->rounds.back();
    REQUIRE(anna.eject(1));
    anna.release(1);
    g.step(0.5);
    REQUIRE(g.grab(1, round) && anna.put_in_bag(0, g.thing(1, bag)));
    g.step(0.5);
    REQUIRE(g.entity(round) == rep::kNoEntity && host.find_soul(magazine)->rounds.back() == round);
    g.check_the_end();
    CHECK_MSG(g.ok(), "%s", g.report().c_str());
    std::map<Soul, int> his, hers;
    host.souls(his);
    anna.souls(hers);
    CHECK(his.count(magazine) && !his.count(round) && hers[round] == 1);
}

TEST(Session_EndsWhileTheHostGripsWhatHasFallenApartHere) {
    // Her revolver lies there. On the host's machine alone a round has fallen out of it by itself, and he closes his hand around it in the
    // moment in which he ends the session. What stays is the revolver with that round in it, or beside it.
    for (const bool grips : {false, true})
        for (int wait = 0; wait < 4; wait++) {
            Game g(2, {.loose = 0, .keyed = 0, .enemies = 0});
            const Soul gun = g.revolver(1, 6);
            const std::vector<Soul> inside = g.world(1).find_soul(gun)->rounds;
            g.world(0).mischief.spills = 1e9;
            g.one();
            g.world(0).mischief.spills = 0;
            CHECK(g.rounds(0, gun) < 6u);
            for (int i = 0; i < wait; i++) g.one();
            if (grips) REQUIRE(g.grab(0, gun));
            g.host().core->session_ended(true);
            g.host().registry.reset();
            for (const std::string& c : g.world(0).crimes) CHECK_MSG(false, "%s", c.c_str());
            const Object* o = g.world(0).find_soul(gun);
            REQUIRE(o && o->stand == Object::Stand::Live);
            std::map<Soul, int> all;
            g.world(0).souls(all);
            for (auto& [s, n] : all) CHECK_MSG(n == 1, "#%u (%s) is there %d times", s, g.ledger.story[s].c_str(), n);
            for (Soul s : inside) CHECK_MSG(all.count(s), "#%u (%s) is gone", s, g.ledger.story[s].c_str());
        }
}

TEST(Session_EndsWhileTheHostClipsHisMagazineToHers) {
    // The game does that without asking anybody, and in the same moment she is gone and he plays on alone: he has both.
    for (const bool lets_go : {false, true}) {
        Game g(2, {.loose = 0, .keyed = 0, .enemies = 0});
        const Soul hers = g.lying(1, kMagazine), his = g.lying(0, kMagazine);
        REQUIRE(g.grab(0, his));
        g.order("his is in his hand");
        REQUIRE(g.world(0).join(0, g.thing(0, hers), false, false));
        if (lets_go) g.world(0).release(0);
        g.host().core->session_ended(true);
        g.host().registry.reset();
        for (const std::string& c : g.world(0).crimes) CHECK_MSG(false, "%s", c.c_str());
        for (Soul s : {his, hers}) {
            const Object* o = g.world(0).find_soul(s);
            CHECK_MSG(o && o->stand == Object::Stand::Live, "%s is not there", s == his ? "his" : "hers");
        }
        std::map<Soul, int> all;
        g.world(0).souls(all);
        for (auto& [s, n] : all) CHECK_MSG(n == 1, "#%u (%s) is there %d times", s, g.ledger.story[s].c_str(), n);
    }
}

TEST(Session_WhatHeHasJustGivenAwayIsStillHis) {
    // In a sandbox he has put a round into his magazine and let go of it, and before it lies still a friend gets it. The host ends the session before he has heard of that gift: by his last word it is Ben's,
    // and Ben goes on in this scene. It lies there, with the round in it.
    int given = 0;
    for (const int gets : {0, 1})
        for (int wait = 0; wait < 6; wait++) {
            Game g(3, {.seed = u64(wait + 1), .loose = 0, .keyed = 0, .enemies = 0});
            g.may_be_invisible = 5;
            World& he = g.world(2);
            const Soul magazine = g.lying(2, kMagazine), round = g.lying(2, kRound);
            const size_t before = g.rounds(2, magazine);
            REQUIRE(g.grab(2, magazine) && g.grab(2, round, 1));
            g.order("he has both");
            g.net.way[2].latency = 0.08;
            REQUIRE(g.until(1, [&] { return he.load(1, g.thing(2, magazine)); }));
            he.release(0);
            he.find_soul(magazine)->settles_at = 1e9;
            for (int i = 0; i < 2 + wait; i++) g.one();
            REQUIRE(g.reach(gets, magazine));
            if (!g.until(0.2, [&] { return g.at(2).registry->find(g.entity(magazine))->owner == gets; })) continue;
            given++;
            g.close_the_game();
            g.step(1);
            CHECK_MSG(g.ok(), "to %d, %d frames:%s", gets, wait, g.report().c_str());
            const Object* o = he.find_soul(magazine, true);
            CHECK_MSG(o && !g.holds(2, magazine) && o->rounds.size() == before + 1 && o->rounds.back() == round, "to %d, %d frames: he has %s", gets, wait, o ? he.describe(o->id).c_str() : "nothing");
        }
    CHECK_MSG(given > 4, "he has given it away %d times", given);
}

TEST(Session_OnlyTheFeatureIsSwitchedOff) {
    // At hers, for a second or for less than the way to the host, while she has just gripped something of ben's, and he something that lies
    // there as hers. Everything is there once when it is on again, and nothing is lost.
    for (const double off : {0.02, 0.1, 1.0})
        for (int wait = 0; wait < 8; wait++) {
            Game g(3);
            const Soul hers = g.lying(1, kGun), his = g.lying(2, kGun), holstered = g.lying(1, kMagazine);
            REQUIRE(g.grab(1, holstered));
            g.step(0.4);
            REQUIRE(g.world(1).store(0, 0));
            g.order("she has something in her holster");
            REQUIRE(g.grab(1, his) && g.grab(2, hers));
            for (int i = 0; i < wait; i++) g.one();
            g.at(1).switch_off();
            g.step(off);
            g.at(1).switch_on();
            g.order("it is on again");
            for (Soul s : {hers, his, holstered}) CHECK_MSG(g.entity(s) != 0, "%.2f s, %d frames: #%u is gone for everybody", off, wait, s);
            CHECK(g.place(holstered).kind == Place::Kind::Slot && int(g.owner(holstered)) == 1);
        }
}

TEST(Session_EndsBeforeItHasBegunForHim) {
    // Anna's own scene stands already, and the host's things have not come yet. What stands there is hers, as if she had never been
    // away.
    int tried = 0;
    for (u64 seed = 1; seed < 9; seed++) {
        Game g(2, {.seed = seed, .hub = true, .loose = 5, .keyed = 2});
        g.change_scene();
        const auto of_the_scene = [&] {
            size_t n = 0;
            for (auto& [t, o] : g.world(1).objects()) n += o->origin == Origin::World && !o->doomed && !o->inside && o->stand == Object::Stand::Live && !o->marked;
            return n;
        };
        REQUIRE(g.until(12, [&] { return !g.at(1).registry->in_world() && of_the_scene() >= 7; }));
        for (int i = 0; i < 3; i++) g.one();
        if (g.at(1).registry->in_world()) continue;
        tried++;
        g.at(1).core->session_ended(true);
        g.at(1).registry.reset();
        CHECK_EQ(of_the_scene(), size_t(7));
    }
    CHECK_MSG(tried >= 2, "only %d times", tried);
}

namespace {
/// He has gripped what she has in her hand, and her machine has given it to him. The host has not heard of that: by his last word it is hers. False: that has not happened.
bool given_away(Game& g, int gives, int gets, Soul s) {
    REQUIRE(g.reach(gets, s));
    const EntityId e = g.id(s);
    return g.until(0.5, [&] { return g.at(gives).registry->find(e)->owner == gets; }) && g.at(gives).registry->find(e)->told_owner() == gives;
}
}  // namespace

TEST(Session_EndsWhenHerHandsAreFull) {
    // Her gun has just been taken out of her hand, and by the last word it is hers. There is room for nothing on her but in an open hand, which the game opens again after a moment. The host goes on, and before the
    // next scene is there the session ends for her too; or it ends in the level, and the grinder comes for her a second later. She has the gun when the game asks what she carries. Only if she stays where
    // she is it lies there when she lets go of it.
    enum class Ends { NotAtAll, BetweenTwoScenes, InTheLevel, AndSheStays };
    for (const Ends ends : {Ends::NotAtAll, Ends::BetweenTwoScenes, Ends::InTheLevel, Ends::AndSheStays}) {
        int tried = 0;
        for (int wait = 0; wait < 12; wait++) {
            Game g(3, {.seed = u64(wait + 1), .loose = 0, .keyed = 0, .enemies = 0});
            g.may_be_invisible = 1.7;
            World& she = g.world(1);
            const Soul gun = g.lying(1, kGun), knife = g.lying(1, kJunk);
            for (int slot : {0, 1, 2}) {
                if (she.in_slot(slot)) continue;
                const Soul one = g.lying(1, kGun);
                REQUIRE(g.grab(1, one) && she.store(0, slot));
            }
            REQUIRE(g.grab(1, gun, 0) && g.grab(1, knife, 1));
            g.order("she has her gun in one hand, and everything else is full");
            REQUIRE(given_away(g, 1, 2, gun));
            she.gripping[0] = false;
            if (ends == Ends::NotAtAll || ends == Ends::BetweenTwoScenes) {
                g.change_scene();
                REQUIRE(g.until(1, [&] { return !g.at(1).registry->in_world(); }));
                for (int i = 0; i < wait; i++) g.one();
                if (!she.find_soul(gun, true)) continue;  // the old scene is gone already
            }
            tried++;
            if (ends != Ends::NotAtAll) g.at(1).core->session_ended(true), g.at(1).registry.reset();
            const auto has_it = [&] {
                const Object* o = she.find_soul(gun, true);
                return o && she.goes_along(o->id);
            };
            CHECK_MSG(has_it(), "%d, %d frames: she does not have it", int(ends), wait);
            const double begin = g.now;
            for (int i = 1; i < 5 * 72; i++) {
                const double now = begin + i * g.rules.frame;
                she.frame_is_over();
                she.step(now, g.rules.frame);
                g.at(1).core->update(now);
                g.at(1).core->late(now, ends == Ends::InTheLevel ? i > 72 : ends != Ends::AndSheStays);
            }
            CHECK_MSG(has_it() == (ends != Ends::AndSheStays) && she.find_soul(gun, true), "%d, %d frames: she has it %d times", int(ends), wait, int(has_it()));
        }
        CHECK_MSG(tried > 3, "%d: only %d times", int(ends), tried);
    }
}

// ---- what the others can rely on

TEST(Races_IntoTheStashBeforeTheAnswer) {
    // Whoever turns out not to have it does not have it in his stash either.
    for (u64 seed = 1; seed < 9; seed++) {
        Game g(3, {.seed = seed});
        const Soul s = g.lying(0, kGun);
        REQUIRE(g.grab(1, s) && g.grab(2, s));
        g.one();
        REQUIRE(g.world(1).put_in_stash(0) && g.world(2).put_in_stash(0));
        g.order("one of them has it in his stash");
        CHECK_EQ(int(g.world(1).find_soul(s, true) != nullptr) + int(g.world(2).find_soul(s, true) != nullptr), 1);
    }
}

TEST(Races_ChangedWhileSomebodyTakesIt) {
    // Anna has changed her gun, and before ben has heard of it he picks it up. What he has in his hand is what she has made of it.
    Game g(3);
    const Soul s = g.lying(1, kGun);
    REQUIRE(g.world(1).toggle_laser(g.thing(1, s)));
    const auto identity = [&](int machine) {
        const rep::Entity* e = g.at(machine).registry->find(g.id(s));
        Content c;
        return e && read(e->state(game::item_state::kContent), e->id, c) ? c.identity : 0;
    };
    const u64 before = identity(1);
    REQUIRE(g.until(2, [&] { return identity(1) != before; }));
    REQUIRE(identity(2) == before && g.grab(2, s));
    g.order("ben has it");
    CHECK(g.holds(2, s));
    CHECK(g.world(2).find_soul(s)->laser);
}

TEST(Races_OutOfWhatIsOutdated) {
    // The same, and he has a round out of it before he knows that it is his. The gun that he gets still has this round in it.
    int tried = 0;
    for (int silent = 0; silent < 2; silent++)
        for (int wait = 0; wait < 5; wait++) {
            Rules rules;
            rules.mischief.silent_births = silent;
            Game g(3, rules);
            const Soul s = g.lying(1, kGun);
            const size_t before = g.rounds(1, s);
            const auto laser = [&](int machine) { return g.world(machine).find_soul(s)->laser; };
            REQUIRE(before > 0 && g.world(1).toggle_laser(g.thing(1, s)) && laser(1));
            const auto written = [&] { return g.at(1).registry->find(g.id(s))->state(game::item_state::kContent); };
            const std::vector<u8> old(written().begin(), written().end());
            REQUIRE(g.until(2, [&] { return !std::equal(old.begin(), old.end(), written().begin(), written().end()); }));
            REQUIRE(!laser(2) && g.grab(2, s));
            for (int i = 0; i < wait; i++) g.one();
            if (!g.at(2).registry->find(g.id(s))->claiming || !g.world(2).eject(0)) continue;
            tried++;
            g.order("each round is there once");
            CHECK(g.holds(2, s) && laser(2));
            CHECK_EQ(g.rounds(2, s), before);
        }
    CHECK_MSG(tried >= 6, "only %d times", tried);
}

TEST(Races_APartOfWhatIsOutdated) {
    // The same with something that has a name of its own already: he pulls the magazine out, or takes the sight off.
    int tried = 0;
    for (int by_sight = 0; by_sight < 2; by_sight++)
        for (int wait = 1; wait < 6; wait++) {
            Game g(3, {.way = {.latency = 0.08}});
            const Soul gun = g.lying(0, kGun), magazine = g.lying(1, kMagazine), sight = g.lying(2, kSight);
            REQUIRE(g.grab(1, gun, 1) && g.grab(1, magazine, 0));
            g.step(0.4);
            REQUIRE(g.world(1).join(0, g.thing(1, gun)));
            g.world(1).release(0);
            REQUIRE(g.grab(1, sight, 0));
            g.step(0.4);
            REQUIRE(g.world(1).join(0, g.thing(1, gun)));
            g.world(1).release(0);
            g.world(1).release(1);
            g.order("a gun with a magazine and a sight lies there");
            const auto laser = [&](int machine) { return g.world(machine).find_soul(gun)->laser; };
            REQUIRE(g.world(1).toggle_laser(g.thing(1, gun)));
            const auto written = [&] { return g.at(1).registry->find(g.id(gun))->state(game::item_state::kContent); };
            const std::vector<u8> old(written().begin(), written().end());
            REQUIRE(g.until(2, [&] { return !std::equal(old.begin(), old.end(), written().begin(), written().end()); }));
            REQUIRE(!laser(2) && g.grab(2, by_sight ? sight : magazine));
            for (int i = 0; i < wait; i++) g.one();
            if (!g.at(2).registry->find(g.id(gun))->claiming || !g.world(2).split(0)) continue;
            tried++;
            g.order("each of them is there once");
            for (Soul s : {gun, magazine, sight}) CHECK_EQ(int(g.owner(s)), 2);
            CHECK(laser(2));
        }
    CHECK_MSG(tried >= 8, "only %d times", tried);
}

TEST(Races_ARoundOutOfAMagazineOutOfABag) {
    // Both have taken the same magazine out of the same bag, and each of them has a round out of it before anybody knows whose it is.
    for (u64 seed = 1; seed < 9; seed++) {
        Game g(3, {.seed = seed});
        const Soul bag = g.lying(0, kBag), magazine = g.lying(0, kMagazine);
        REQUIRE(g.grab(0, magazine));
        g.step(0.2);
        REQUIRE(g.world(0).put_in_bag(0, g.thing(0, bag)));
        g.order("in the bag");
        REQUIRE(g.world(1).take_from_bag(0, g.thing(1, bag)) && g.world(2).take_from_bag(0, g.thing(2, bag)));
        g.one();
        REQUIRE(g.world(1).eject(0) && g.world(2).eject(0));
        g.order("each round is there once");
    }
}

TEST(Races_TheRightGunIsBlamed) {
    // Ben has a magazine of his own in one hand and one in the other that anna gets. A round comes out of his own one in the
    // moment in which something happens to hers.
    for (u64 seed = 1; seed < 9; seed++) {
        Game g(3, {.seed = seed});
        const Soul own = g.lying(2, kMagazine), hers = g.lying(0, kMagazine);
        REQUIRE(g.grab(2, own, 1));
        g.order("ben has one");
        const size_t before = g.rounds(2, own);
        REQUIRE(g.grab(1, hers) && g.grab(2, hers, 0));
        for (int i = 0; i < 2; i++) g.one();
        REQUIRE(g.world(2).eject(1) && g.world(2).fire(0));
        g.order("each of them has one, and the round is there");
        CHECK_EQ(g.rounds(2, own), before - 1);
    }
}

TEST(Races_ARoundOutOfWhatHasSlidOut) {
    // His gun lies there, and a magazine slides out of it. He grips the gun again and takes a round out of the magazine, and then he hears that she has been faster
    // with the gun. The magazine has been his all the time, and so is the round.
    int lost_the_gun = 0;
    for (int seed = 1; seed < 160; seed++) {
        Game g(3, {.seed = u64(seed), .loose = 0, .keyed = 0, .enemies = 0});
        g.may_be_invisible = 1.7;
        World &she = g.world(1), &he = g.world(2);
        const Soul gun = g.lying(2, kGun), magazine = g.lying(2, kMagazine);
        REQUIRE(g.grab(2, magazine));
        g.step(0.3);
        REQUIRE(g.until(1, [&] { return he.join(0, g.thing(2, gun), true); }));
        he.release(0);
        g.net.way[2].latency = 0.12;
        he.mischief.trembles = 0.0001f;  // so it is looked at in every frame
        bool lay = false;
        g.until(3, [&] {
            const bool in_it = he.find_soul(magazine)->group != nullptr;
            lay |= in_it && g.place(gun).kind == Place::Kind::Free;
            return !in_it;
        });
        he.mischief.trembles = 0;
        if (!lay) continue;
        bool hers = false;
        const int when = 2 + seed % 20;
        for (int i = 1; i < 40; i++) {
            g.one();
            if (const Object* o = she.find_soul(gun); !hers && o && !o->group) hers = g.grab(1, gun);
            if (i == when) g.grab(2, gun, 1);
            if (i == when + 1) he.pull(0, g.thing(2, magazine));
        }
        g.order("each has what is his");
        lost_the_gun += g.holds(1, gun);
    }
    CHECK_MSG(lost_the_gun > 5, "she has been faster %d times", lost_the_gun);
}

TEST(Races_OutOfABagThatHasJustGoneBack) {
    // In the hub he puts his gun into the host's bag, which is his only for that. As soon as it has gone back he takes the gun out again and lets it fall, and she
    // takes it out on her machine: before the host has heard of the one he can hear of the other. From then on there is no gun at his any more.
    int she_is_faster = 0;
    for (int wait = 0; wait < 40; wait++) {
        Game g(3, {.seed = u64(wait + 1), .way = {.latency = 0.01}, .hub = true, .loose = 0, .keyed = 0, .enemies = 0});
        World &she = g.world(1), &he = g.world(2);
        const Soul bag = g.lying(0, kBag), gun = g.lying(2, kGun);
        REQUIRE(g.grab(2, gun));
        g.order("he has it in his hand");
        const auto owner = [&] { return g.at(2).registry->find(g.entity(bag))->owner; };
        REQUIRE(he.put_in_bag(0, g.thing(2, bag)));
        REQUIRE(g.until(2, [&] { return owner() == 2; }));
        REQUIRE(g.until(3, [&] { return owner() == 0; }));
        for (int i = 0; i < wait; i++) g.one();
        REQUIRE(he.take_from_bag(0, g.thing(2, bag)));
        g.one();
        he.release(0);
        she_is_faster += g.until(0.3, [&] { return she.take_from_bag(0, g.thing(1, bag)); });
        g.order("one of them has taken it out");
        CHECK(g.entity(gun) != 0);
    }
    CHECK_MSG(she_is_faster > 0, "she has never been the faster one");
}

TEST(Races_AMachineWantsTwoThingsAndLosesOne) {
    // The other one was to be used up with it. It looks like his until the host has said no, and he opens it in between.
    for (int wait = 0; wait < 12; wait++) {
        Game g(3);
        const Soul box = g.lying(0, kBox), other = g.lying(0, kJunk);
        REQUIRE(g.grab(2, other));
        for (int i = 0; i < 4; i++) g.one();
        g.at(1).core->take_first({g.thing(1, box), g.thing(1, other)}, [](bool) {});
        REQUIRE(g.world(1).grab(0, g.thing(1, box)));
        for (int i = 0; i < wait; i++) g.one();
        g.world(1).open_box(0);
        g.order("three rounds, in the box or not");
    }
}

TEST(Races_ARoundOutOfOneOfTwoThatAMachineWants) {
    // Her machine wants a revolver and something else, and while it waits she pulls a round out of the revolver. The host has just done the same, and has dropped the round. As soon as she hears of that hers
    // is not there any more, whatever becomes of the rest: nobody sees it twice.
    for (int later = 1; later < 5; later++) {
        Game g(2, {.way = {.latency = 0.08}, .loose = 0, .keyed = 0, .enemies = 0});
        const Soul gun = g.revolver(0, 2), other = g.lying(0, kJunk), round = g.world(0).find_soul(gun)->rounds.back();
        REQUIRE(g.world(0).pull(0, g.thing(0, gun)));
        g.one();
        g.world(0).release(0);
        for (int i = 1; i < later; i++) g.one();
        g.at(1).core->take_first({g.thing(1, gun), g.thing(1, other)}, [](bool) {});
        REQUIRE(g.world(1).pull(0, g.thing(1, gun)));
        for (int i = 0; i < 20; i++) {
            g.one();
            CHECK_MSG(g.world(1).pictures(round) <= 1, "%d and %d frames: she sees it %d times", later, i, g.world(1).pictures(round));
        }
        g.order("he has dropped the round");
        CHECK(g.world(0).find_soul(round, true) && !g.world(1).find_soul(round, true));
    }
}

TEST(Races_ABoxOutOfABagIsOpenedAtOnce) {
    // The box is gone before anybody asks what the rounds came out of.
    for (int wait = 0; wait < 8; wait++) {
        Game g(3);
        const Soul bag = g.lying(0, kBag), box = g.lying(0, kBox);
        REQUIRE(g.grab(0, box));
        g.step(0.2);
        REQUIRE(g.world(0).put_in_bag(0, g.thing(0, bag)));
        g.order("in the bag");
        REQUIRE(g.world(1).take_from_bag(0, g.thing(1, bag)) && g.world(2).take_from_bag(0, g.thing(2, bag)));
        for (int i = 0; i < wait; i++) g.one();
        g.world(1).open_box(0);
        g.world(2).open_box(0);
        g.order("three rounds");
    }
}

TEST(Races_TheBagIsPutDownWithSomethingNewInIt) {
    // It is his own bag, put down in the moment in which something goes into it: there is no moment with both.
    for (int wait = 0; wait < 20; wait++) {
        Game g(2);
        const Soul bag = g.lying(1, kBag), thing = g.lying(1, kJunk);
        REQUIRE(g.grab(1, bag, 1));
        g.step(0.3);
        REQUIRE(g.grab(1, thing));
        g.step(0.3);
        g.world(1).release(1);
        for (int i = 0; i < wait; i++) g.one();
        REQUIRE(g.world(1).put_in_bag(0, g.thing(1, bag)));
        g.order("in the bag");
    }
}

TEST(Races_LostAndGotBackAndLostAgain) {
    // Ben has just lost it, and has it back at once. It lies there again, he grips it to use it up, and anna is faster.
    int tried = 0;
    for (int wait = 0; wait < 6; wait++) {
        Game g(3, {.way = {.latency = 0.015}});
        const Soul s = g.lying(0, kJunk);
        REQUIRE(g.grab(1, s) && g.grab(2, s));
        REQUIRE(g.until(1, [&] { return !g.holds(2, s); }));
        const double lost = g.now;
        g.world(1).release(0);
        REQUIRE(g.until(1, [&] { return g.grab(2, s); }));
        g.one();
        g.world(2).release(0);
        REQUIRE(g.until(1, [&] { return g.at(1).registry->find(g.id(s))->owner == 2 && g.grab(1, s); }));
        for (int i = 0; i < wait; i++) g.one();
        if (g.now - lost > 0.35 || !g.grab(2, s)) continue;
        tried++;
        g.one();
        if (g.holds(2, s) && g.at(2).core->secure(g.thing(2, s))) g.world(2).use_up(g.thing(2, s), "recycled");
        g.order("used up, or in anna's hand");
    }
    CHECK_MSG(tried >= 3, "only %d times", tried);
}

TEST(Races_GoneAndBackWhileHeHearsNothing) {
    // Anna hears nothing for two seconds. Meanwhile somebody takes a round out of her magazine that lies there, and as this is the
    // hub it goes back to her. All of that arrives in one frame: her magazine is not the one that she still has there.
    for (int by_hand = 0; by_hand < 2; by_hand++) {
        Game g(3, {.hub = true, .loose = 0, .keyed = 0, .enemies = 0});
        const Soul magazine = g.lying(1, kMagazine);
        const size_t before = g.rounds(1, magazine);
        g.net.outage(1, 2);
        if (by_hand) {
            REQUIRE(g.world(2).pull(0, g.thing(2, magazine)));
        } else {
            // She holds it, and he has asked for it before.
            REQUIRE(g.grab(2, magazine));
            g.step(0.4);
            REQUIRE(g.world(2).eject(0));
            g.world(2).release(0);
        }
        g.step(1);
        g.order("each round is there once");
        for (int i = 0; i < 3; i++) CHECK_EQ(g.rounds(i, magazine), before - 1);
        CHECK_EQ(int(g.owner(magazine)), by_hand ? 1 : 2);
    }
}

TEST(Races_WhatHeDidWhileItWasAwayDoesNotCount) {
    // He needs her box and her magazine for a moment, and they come back as they were. She has not heard of any of it, opens the one
    // and takes a round out of the other. Both are hers again when the answer comes, but were not when she did it.
    Game g(3, {.hub = true, .loose = 0, .keyed = 0, .enemies = 0});
    const Soul box = g.lying(1, kBox), magazine = g.lying(1, kMagazine);
    const size_t in_the_box = g.rounds(1, box), in_the_magazine = g.rounds(1, magazine);
    g.may_be_invisible = 1.7;  // to her the box is open for as long as she hears nothing
    g.net.outage(1, 2);
    g.at(2).core->secure(g.thing(2, box));
    g.at(2).core->secure(g.thing(2, magazine));
    g.step(0.6);
    REQUIRE(g.grab(1, box, 1));
    g.step(0.1);
    REQUIRE(g.world(1).open_box(1));
    REQUIRE(g.world(1).pull(0, g.thing(1, magazine)));
    g.order("each round is there once");
    for (int i = 0; i < 3; i++) {
        CHECK_EQ(g.rounds(i, box), in_the_box);
        CHECK_EQ(g.rounds(i, magazine), in_the_magazine);
    }
}

TEST(Races_AHandfulWithOneThatIsNotHers) {
    // Anna pulls a round out of a magazine that lies there, takes up another one with the same hand and puts both into her bag. All of
    // that before the first answer comes: ben has been faster with the second one. The first one is hers, and stays hers.
    int lost = 0;
    for (int ahead = 0; ahead < 8; ahead++)
        for (int own = 0; own < 2; own++) {
            Game g(3, {.way = {.latency = 0.08}});
            const Soul bag = g.lying(1, kBag), magazine = g.lying(own, kMagazine), round = g.lying(0, kRound), hers = g.lying(1, kRound);
            World& anna = g.world(1);
            if (own) REQUIRE(g.grab(1, hers));
            g.order("everything lies there");
            REQUIRE(g.grab(2, round));
            for (int i = 0; i < ahead; i++) g.one();
            if (!own) REQUIRE(anna.pull(0, g.thing(1, magazine)));
            if (!anna.scoop(0, g.thing(1, round))) continue;
            g.one();
            REQUIRE(g.until(0.05, [&] { return anna.put_in_bag(0, g.thing(1, bag)); }));
            g.order("each round is there once");
            if (g.entity(round)) lost++;  // else she was faster, and it is in her bag
            if (own) CHECK(anna.find_soul(hers) != nullptr);
        }
    CHECK_MSG(lost > 5, "only %d times", lost);
}

TEST(Races_ItFallsOutOfTheHolster) {
    // Ben is taking it out of anna's holster in the moment in which it falls out and into a machine.
    for (int wait = 0; wait < 8; wait++) {
        Game g(3);
        const Soul s = g.lying(1, kJunk);
        REQUIRE(g.grab(1, s));
        g.step(0.3);
        REQUIRE(g.world(1).store(0, 2));
        g.order("in anna's holster");
        REQUIRE(g.reach(2, s));
        for (int i = 0; i < wait; i++) g.one();
        const Thing t = g.thing(1, s);
        if (g.world(1).in_slot(2) != t) continue;
        g.world(1).take_away(t);
        g.one();
        if (g.at(1).core->mine(t) && g.at(1).core->secure(t)) g.world(1).use_up(t, "recycled");
        g.order("used up, or in ben's hand");
    }
}

TEST(Races_TouchedThenGrippedThenUsedUp) {
    // Anna pushes it, and asks for it by that. It lies there for everybody all the same: she grips it, and before the host has heard that he takes it himself. The answer to
    // her first asking says nothing about that, so she must not use it up yet.
    int used = 0;
    for (int grips = 1; grips < 6; grips++)
        for (int he = 1; he < 9; he++) {
            Game g(2);
            const Soul s = g.lying(0, kJunk);
            const Thing t = g.thing(1, s);
            REQUIRE(g.at(1).core->wake(t));
            for (int i = 1; i < 16; i++) {
                g.one();
                if (i == grips && !g.grab(1, s)) break;  // she sees it in his hand
                if (i == he) g.grab(0, s);
                if (i < grips || !g.holds(1, s) || !g.at(1).core->secure(g.thing(1, s))) continue;
                g.world(1).use_up(g.thing(1, s), "recycled");
                used++;
                break;
            }
            g.order("used up, or in his hand");
        }
    CHECK_MSG(used >= 10, "only %d times", used);
}

namespace {

/// So many rounds in one hand of his, one by one.
std::vector<Soul> handful(Game& g, int machine, int many, int hand = 0) {
    std::vector<Soul> all;
    for (int i = 0; i < many; i++) all.push_back(g.lying(machine, kRound));
    REQUIRE(g.grab(machine, all[0], hand));
    for (int i = 1; i < many; i++) REQUIRE(g.world(machine).scoop(hand, g.thing(machine, all[size_t(i)])));
    g.order("rounds in a hand");
    return all;
}

}  // namespace

TEST(Stacks_InAHolster) {
    // Put away together the rounds are one thing. The trigger takes the first of them out, and the rest stays; the grip takes all.
    for (int machine = 0; machine < 2; machine++) {
        Game g(3);
        std::vector<Soul> rounds = handful(g, machine, 5);
        REQUIRE(g.world(machine).store(0, 2));
        g.order("a stack in his holster");
        while (rounds.size() > 2) {
            REQUIRE(g.world(machine).draw_one(0, 2));
            const Soul out = g.world(machine).find(g.world(machine).in_hand(0)[0])->soul;
            g.order("one of them is in his hand");
            CHECK(g.place(out).kind == Place::Kind::Hand);
            std::erase(rounds, out);
            int hang = 0;
            for (Soul s : rounds) hang += g.place(s).kind == Place::Kind::Slot;
            CHECK_EQ(hang, 1);  // the others are parts of that
            g.world(machine).release(0);
            g.order("it lies there");
        }
        REQUIRE(g.world(machine).draw(0, 2));
        g.order("the last two are in his hand");
        for (Soul s : rounds) CHECK(g.place(s).kind == Place::Kind::Hand);
    }
}

TEST(Stacks_AreAskedForOnce) {
    // Out of his holster, where everybody could take them, and all at once: one word to the others, and not one for each round, about all of them.
    for (int machine = 0; machine < 2; machine++) {
        Game g(3);
        const std::vector<Soul> rounds = handful(g, machine, 5);
        REQUIRE(g.world(machine).store(0, 2));
        g.order("a stack in his holster");
        std::map<EntityId, int> before = g.at(2).owners_told;
        REQUIRE(g.world(machine).draw(0, 2));
        g.order("in his hand");
        for (Soul s : rounds) CHECK_EQ(g.at(2).owners_told[g.id(s)] - before[g.id(s)], 1);
    }
}

TEST(Stacks_TheGameJoinsThemToWhatIsGone) {
    // As the game did it on Christmas Eve: she takes the first round of a stack out, and it goes on saying that the others are joined to that one, which has them no more. Whatever it says, a
    // frame has an end, the others hear of nothing twice, and when it says the right thing again all is as it was.
    for (int machine = 0; machine < 2; machine++) {
        Game g(3);
        const std::vector<Soul> rounds = handful(g, machine, 5);
        World& w = g.world(machine);
        REQUIRE(w.store(0, 2));
        g.order("a stack in her holster");
        g.quiet_log = true;
        std::map<EntityId, int> before = g.at(2).owners_told;
        REQUIRE(w.draw_one(0, 2));
        const Thing first = w.in_hand(0)[0];
        for (Soul s : rounds)
            if (const Thing t = g.thing(machine, s); t != first) w.misnamed[t] = first;
        g.step(2);
        CHECK_MSG(w.asked_misnamed < 3000, "asked %d times", w.asked_misnamed);
        CHECK(g.at(machine).core->troubles().strange_groups > 0);
        for (Soul s : rounds) CHECK_EQ(g.at(2).owners_told[g.id(s)] - before[g.id(s)], 1);
        CHECK(g.place(w.find(first)->soul).kind == Place::Kind::Hand);
        w.misnamed.clear();
        g.quiet_log = false;
        g.order("one in her hand, the rest in the holster");
    }
}

TEST(Stacks_AFriendTakesOneThatTheGameNamesWrongly) {
    // The same nonsense while somebody else takes the stack out of her holster: what she loses is gone through group by group.
    for (int machine = 0; machine < 2; machine++) {
        Game g(3);
        const Soul junk = g.lying(machine, kJunk);
        const std::vector<Soul> rounds = handful(g, machine, 4);
        World& w = g.world(machine);
        REQUIRE(w.store(0, 2));
        g.order("a stack in her holster");
        g.quiet_log = true;
        const auto leads = std::find_if(rounds.begin(), rounds.end(), [&](Soul s) { return g.place(s).kind == Place::Kind::Slot; });
        REQUIRE(leads != rounds.end() && g.reach(2, *leads));
        for (Soul s : rounds)
            if (s != *leads) w.misnamed[g.thing(machine, s)] = g.thing(machine, junk);
        g.step(1);
        CHECK_EQ(int(g.owner(*leads)), 2);
        CHECK_EQ(int(g.owner(junk)), machine);
        CHECK_MSG(w.asked_misnamed < 3000, "asked %d times", w.asked_misnamed);
        w.misnamed.clear();
        g.quiet_log = false;
        g.order("in ben's hand");
    }
}

TEST(Frame_ASightGoesOntoAGunThatIsJustMade) {
    // Off one gun and onto another one, all in the frame in which that is born. It is not finished before the next frame, and so nothing can be said of the sight, which the first one misses.
    for (int machine = 0; machine < 2; machine++) {
        Game g(3);
        const Soul gun = g.lying(machine, kGun), sight = g.lying(machine, kSight);
        World& w = g.world(machine);
        REQUIRE(g.grab(machine, sight) && g.grab(machine, gun, 1));
        g.order("one in each hand");
        REQUIRE(w.join(0, g.thing(machine, gun)));
        w.release(1);
        g.order("joined");
        REQUIRE(w.split(0));
        const Thing taken = g.thing(machine, sight);
        if (w.in_hand(0)[0] != taken) REQUIRE(w.grab(1, taken));
        const Thing other = g.make(machine, kGun);
        REQUIRE(w.join(w.in_hand(0)[0] == taken ? 0 : 1, other));
        g.order("on the other gun");
        CHECK(g.place(sight).kind == Place::Kind::Part && g.place(sight).of == g.at(machine).entity(other));
    }
}

TEST(Races_NobodySaysWhatTheRoundsCameOutOf) {
    // As above, in a game that does not tell: the box is gone, and it was in doubt itself.
    for (int wait = 1; wait < 5; wait++) {
        Rules rules;
        rules.mischief.silent_births = 1;
        Game g(3, rules);
        const Soul bag = g.lying(0, kBag), box = g.lying(0, kBox);
        REQUIRE(g.grab(0, box));
        g.step(0.2);
        REQUIRE(g.world(0).put_in_bag(0, g.thing(0, bag)));
        g.order("in the bag");
        REQUIRE(g.world(1).take_from_bag(0, g.thing(1, bag)) && g.world(2).take_from_bag(0, g.thing(2, bag)));
        for (int i = 0; i < wait; i++) g.one();
        g.world(1).open_box(0);
        g.world(2).open_box(0);
        g.order("three rounds");
    }
}

TEST(Races_GivenAndUsedUpAtOnce) {
    // Ben grips what anna holds, and she uses it up at any moment until he has it.
    for (int wait = 0; wait < 14; wait++) {
        Game g(3);
        const Soul s = g.lying(1, kMagazine);
        REQUIRE(g.grab(1, s));
        g.order("anna holds it");
        REQUIRE(g.reach(2, s));
        for (int i = 0; i < wait; i++) g.one();
        if (g.holds(1, s)) g.world(1).use_up(g.thing(1, s), "used up");
        g.order("gone, or ben has it");
    }
}

TEST(Races_GivenWhileItFalls) {
    // Ben has gripped it, and anna lets go before she hears of it: everybody sees it where it comes to rest.
    for (int wait = 0; wait < 14; wait++) {
        Game g(3);
        const Soul s = g.lying(1, kJunk);
        REQUIRE(g.grab(1, s));
        g.order("anna holds it");
        REQUIRE(g.reach(2, s));
        for (int i = 0; i < wait / 2; i++) g.one();
        g.world(2).release(0);
        for (int i = 0; i < wait; i++) g.one();
        g.world(1).release(0, true);
        g.order("it lies there");
    }
}

TEST(Races_AnEnemyLosesWhatAGuestWasFasterToTake) {
    for (int wait = 0; wait < 8; wait++) {
        Game g(2, {.enemies = 1});
        const Soul s = g.lying(0, kGun);
        const EntityId enemy = g.enemies.front();
        REQUIRE(g.grab(1, s));
        for (int i = 0; i < wait; i++) g.one();
        Object& o = *g.world(0).find_soul(s);
        if (g.world(0).enemy_can_take(o.id)) {
            g.world(0).enemy_takes(o.id, enemy);
            if (!g.host().core->with_enemy(o.id, enemy, Place::Kind::EnemyHand, 0, {})) g.world(0).enemy_drops(o.id);
        }
        g.order("one of them has it");
        // Whoever has it now, it lies there when he has let go.
        if (g.holds(1, s)) {
            g.world(1).release(0);
        } else {
            g.host().core->let_go(g.thing(0, s));
            g.world(0).enemy_drops(g.thing(0, s));
        }
        g.order("it lies there");
        REQUIRE(g.grab(1, s));
        g.order("and can be taken");
        g.world(1).release(0);
        g.order("and put down");
        // Taken over by the host by leaving: it must not be in the enemy's hand again.
        g.at(1).vanish();
        g.order("without her");
        CHECK(g.place(s).kind == Place::Kind::Free);
    }
}

TEST(World_IntoABagThatIsNobodysYet) {
    // The scene stands on anna's machine, its world is not open there yet, and she puts something of her own into a bag that
    // her machine has made for the level. Then the host goes on. It is still hers.
    int tried = 0;
    for (u64 seed = 1; seed < 6; seed++) {
        Game g(2, {.seed = seed, .hub = true, .loose = 40});
        const Soul s = g.lying(1, kJunk);
        REQUIRE(g.grab(1, s));
        g.order("in her hand");
        g.change_scene();
        World& anna = g.world(1);
        const auto bag = [&]() -> Thing {
            for (auto& [t, o] : anna.objects())
                if (o->def == kBag && o->origin == Origin::World && !o->inside && anna.can_grip(*o)) return t;
            return 0;
        };
        const auto before_it_opens = [&] { return !g.at(1).registry->in_world() && g.holds(1, s) && bag() != 0; };
        REQUIRE(g.until(2, [&] { return !g.at(1).registry->in_world(); }));  // the old one has ended
        REQUIRE(g.until(12, before_it_opens));
        for (int i = 0; i < 3; i++) g.one();
        if (!before_it_opens() || !anna.put_in_bag(0, bag())) continue;
        tried++;
        g.change_scene();
        REQUIRE(g.until(12, [&] { return g.everybody_in(); }));
        g.order("in the next scene");
        CHECK_MSG(anna.find_soul(s) != nullptr, "seed %d: it is gone", int(seed));
    }
    CHECK_MSG(tried >= 2, "only %d times", tried);
}

TEST(World_AGunIntoABagThatIsReplaced) {
    // The same, and then the world opens for her: the host's bag comes instead of the one of her level. Her gun lies there now,
    // with its magazine.
    int tried = 0;
    for (u64 seed = 1; seed < 12; seed++) {
        Game g(2, {.seed = seed, .hub = true, .loose = 40});
        const Soul gun = g.revolver(1, 1), magazine = g.lying(1, kMagazine);
        REQUIRE(g.grab(1, gun) && g.grab(1, magazine, 1));
        g.step(0.3);
        REQUIRE(g.world(1).join(1, g.thing(1, gun)));
        g.order("her gun has a magazine");
        g.world(1).release(1);
        g.change_scene();
        World& anna = g.world(1);
        const auto bag = [&]() -> Thing {
            for (auto& [t, o] : anna.objects())
                if (o->def == kBag && o->origin == Origin::World && !o->inside && anna.can_grip(*o)) return t;
            return 0;
        };
        REQUIRE(g.until(2, [&] { return !g.at(1).registry->in_world(); }));
        REQUIRE(g.until(12, [&] { return !g.at(1).registry->in_world() && g.holds(1, gun) && bag() != 0; }));
        for (int i = 0; i < 3; i++) g.one();
        if (g.at(1).registry->in_world() || !anna.put_in_bag(0, bag())) continue;
        tried++;
        REQUIRE(g.until(12, [&] { return g.everybody_in(); }));
        g.order("in the open");
        CHECK_MSG(anna.find_soul(gun) && anna.find_soul(magazine), "seed %d: one of them is gone", int(seed));
    }
    CHECK_MSG(tried >= 2, "only %d times", tried);
}

TEST(World_WhatIsInABagThatStaysCannotBeTaken) {
    Game g(3);
    const Soul bag = g.lying(0, kBag), thing = g.lying(0, kGun);
    REQUIRE(g.grab(0, thing));
    g.step(0.2);
    REQUIRE(g.world(0).put_in_bag(0, g.thing(0, bag)));
    g.order("in the host's bag");
    g.change_scene();
    REQUIRE(g.until(1, [&] { return !g.at(1).registry->in_world() && !g.at(2).registry->in_world(); }));
    // The old scene still stands for a moment.
    bool out = false;
    for (int m : {1, 2})
        if (g.thing(m, bag) != 0) out |= g.world(m).take_from_bag(0, g.thing(m, bag)) && g.world(m).put_in_stash(0);
    REQUIRE(out);
    REQUIRE(g.until(12, [&] { return g.everybody_in(); }));
    g.order("in the next scene");
    for (int m : {1, 2}) CHECK(g.world(m).find_soul(thing) == nullptr);
}

TEST(World_IntoABagThatStaysBetweenTwoChanges) {
    // She has just reached into the host's bag when he goes on: whether she has got it nobody will ever say, so it stays behind. She
    // puts her own knife into it, and he goes on once more. That does not make the knife a part of the bag: she still has it.
    int tried = 0;
    for (u64 seed = 1; seed < 40; seed++) {
        Game g(3, {.seed = seed, .hub = true});
        const Soul bag = g.lying(0, kBag), in_it = g.lying(0, kSight), knife = g.lying(1, kJunk);
        REQUIRE(g.grab(0, in_it));
        g.step(0.3);
        REQUIRE(g.until(1, [&] { return g.world(0).put_in_bag(0, g.thing(0, bag)); }));
        REQUIRE(g.grab(1, knife));
        g.order("a sight is in the bag, and she has her knife in her hand");
        World& anna = g.world(1);
        REQUIRE(anna.take_from_bag(1, g.thing(1, bag)));
        g.one();
        g.change_scene();
        REQUIRE(g.until(3, [&] { return g.host().playing(); }));
        const auto there = [&] { return anna.find_soul(knife) && anna.find_soul(bag) && !g.at(1).registry->in_world(); };
        if (!there() || !anna.put_in_bag(0, g.thing(1, bag))) continue;
        g.change_scene();
        const auto world = g.host().registry->world();
        REQUIRE(g.until(1, [&] { return g.at(1).registry->world() == world; }));
        g.one();
        if (!there()) continue;  // her old scene is gone already
        tried++;
        if (anna.find_soul(knife)->inside) anna.take_from_bag(0, g.thing(1, bag));
        else g.grab(1, knife);
        REQUIRE(g.until(12, [&] { return g.everybody_in() && g.at(1).registry->world() == world; }));
        g.order("in the next scene but one");
        CHECK(anna.find_soul(knife) != nullptr);
    }
    CHECK_MSG(tried >= 3, "only %d times", tried);
}

TEST(World_OutOfAFriendsBagInTheLastMoment) {
    // The host takes a gun out of anna's bag in the very frame in which he goes on. He has not looked at it since, and nobody can be asked
    // any more. For her it is still in there, and she takes it along.
    int taken = 0;
    for (u64 seed = 1; seed < 12; seed++)
        for (const bool into_his_own : {false, true}) {
            Game g(3, {.seed = seed});
            const Soul bag = g.lying(1, kBag), gun = g.lying(1, kGun), his = g.lying(0, kBag);
            REQUIRE(g.grab(1, gun));
            g.step(0.3);
            REQUIRE(g.until(1, [&] { return g.world(1).put_in_bag(0, g.thing(1, bag)); }));
            g.order("a gun is in her bag");
            REQUIRE(g.grab(0, his, 1));
            g.order("he has a bag in his other hand");
            World& host = g.world(0);
            REQUIRE(host.take_from_bag(0, g.thing(0, bag)));
            if (into_his_own) REQUIRE(host.put_in_bag(0, g.thing(0, his)));
            g.change_scene();
            g.step(0.2);
            const bool hers = g.at(1).world->take_from_bag(0, g.thing(1, bag));  // else her old scene is gone already
            taken += hers;
            REQUIRE(g.until(12, [&] { return g.everybody_in(); }));
            g.order("in the next scene");
            CHECK_EQ(g.world(1).find_soul(gun) != nullptr, hers);
            CHECK(host.find_soul(gun) == nullptr);
            CHECK(host.find_soul(his) != nullptr);
        }
    CHECK_MSG(taken > 5, "only %d times", taken);
}

TEST(World_TakenOffAndGivenBackWhenTheHostGoesOn) {
    // In the hub he clips a magazine of his to one of hers that lies there, and takes it off again. Hers falls and goes back to her at once, and before the host has
    // heard of either he goes on: by his last word hers is a part of what he has in his hand, and it goes along with him.
    int hers = 0, his = 0;
    for (int seed = 1; seed <= 32; seed++) {
        Game g(3, {.seed = u64(seed), .hub = true, .loose = 0, .keyed = 0, .enemies = 0});
        g.may_be_invisible = 5;
        for (int p = 1; p < 3; p++) g.net.way[p].latency = 0.5;  // longer than it takes until it lies still
        World& he = g.world(2);
        const Soul lies = g.lying(1, kMagazine), in_hand = g.lying(2, kMagazine);
        REQUIRE(g.grab(2, in_hand));
        g.step(0.5);
        REQUIRE(g.until(5, [&] { return he.join(0, g.thing(2, lies)); }));
        g.step(3);
        REQUIRE(he.split(0));
        if (g.holds(2, lies)) continue;
        // By chance hers has led the two, and then his hand has been on it, and it is his.
        if (!g.until(2, [&] { return g.at(2).registry->find(g.entity(lies))->owner == 1; })) continue;
        for (int i = 0; i < seed % 6 * 10; i++) g.one();
        const std::vector<int> all = in_the_next_scene(g, lies);
        CHECK_MSG(sum(all) == 1 && all[0] == 0, "seed %d: they have%s", seed, told(all).c_str());
        hers += all[1], his += all[2];
    }
    CHECK_MSG(hers > 0 && his > 0, "she has had it %d times, and he %d times", hers, his);
}

TEST(World_JoinedToHersWhileNothingGetsThrough) {
    // In the hub he clips his magazine to one of hers that lies there, or pushes it into a gun of hers. Just then nothing gets through for a while. All of it goes to her, as always,
    // and before anybody has heard of that the host goes on: by his last word his magazine is his, and it is the one that it was, with its rounds.
    for (const u16 into : {u16(kMagazine), u16(kGun)}) {
        int gone = 0;
        for (const double silent : {0.3, 0.6, 1.2})
            for (int seed = 1; seed < 7; seed++) {
                Game g(3, {.seed = u64(seed), .hub = true, .loose = 0, .keyed = 0, .enemies = 0});
                g.may_be_invisible = 5;
                World& he = g.world(2);
                const Soul lies = g.lying(1, into), own = g.lying(2, kMagazine);
                const std::vector<Soul> rounds = he.find_soul(own)->rounds;
                REQUIRE(g.grab(2, own));
                g.step(1);
                REQUIRE(g.until(2, [&] { return he.join(0, g.thing(2, lies)); }));
                he.release(0);
                g.outage(2, silent);
                g.step(silent - 0.05);
                gone += g.at(2).registry->find(g.entity(own))->owner == 1;
                const std::vector<int> all = in_the_next_scene(g, own);
                CHECK_MSG(sum(all) == 1 && all[2] == 1, "into a %s, %.1f s, seed %d: they have%s", name_of(into), silent, seed, told(all).c_str());
                std::map<Soul, int> his;
                he.souls(his);
                for (Soul r : rounds) CHECK_MSG(his[r] == 1, "into a %s, %.1f s, seed %d: a round of his is there %d times", name_of(into), silent, seed, his[r]);
            }
        CHECK_MSG(gone > 5, "into a %s: it has gone to her %d times", name_of(into), gone);
    }
}

TEST(World_TwoMagazinesInOneHand) {
    // He clips a magazine of his to one of hers that lies there, which the game does without asking anybody, and the host goes on, or has done so already: before he has heard of that, or while the old scene still
    // stands. His goes along with him, and hers does not. In the hub also when he lets go of both in that very frame: the game collects what lies there.
    int before = 0, after = 0;
    for (const auto [hub, lets_go] : {std::pair{false, false}, std::pair{true, false}, std::pair{true, true}})
        for (const int who : {1, 2})
            for (int wait = 0; wait < 24; wait += wait < 6 ? 1 : 3) {
                Game g(3, {.seed = u64(wait + 1), .hub = hub, .loose = 0, .keyed = 0, .enemies = 0});
                g.may_be_invisible = 1.7;
                World& he = g.world(who);
                const Soul lies = g.lying(who == 1 ? 2 : 1, kMagazine), own = g.lying(who, kMagazine);
                REQUIRE(g.grab(who, own));
                g.order("his is in his hand");
                g.change_scene();
                for (int i = 0; i < wait; i++) g.one();
                const bool knows = !g.at(who).playing();
                if (!he.find_soul(lies) || !he.holds(0) || !he.join(0, g.thing(who, lies), false, false)) continue;
                if (lets_go) he.release(0);
                (knows ? after : before)++;
                const auto world = g.host().registry->world();
                REQUIRE(g.until(12, [&] { return g.everybody_in() && g.at(who).registry->world() == world; }));
                g.order("in the next scene");
                const std::string how = testing::format("%s, %d, %d frames%s", hub ? "hub" : "level", who, wait, lets_go ? ", and he lets go" : "");
                CHECK_MSG(he.find_soul(own, true) && (hub || g.holds(who, own)), "%s: %s", how.c_str(), g.look_at(who, own).c_str());
                CHECK_MSG(!he.find_soul(lies, true), "%s: he has hers", how.c_str());
            }
    CHECK_MSG(before > 6 && after > 6, "%d times he did not know it yet, %d times he did", before, after);
}

TEST(World_IntoABagThatIsJustComingBack) {
    // In the hub he has put something into her bag, and it goes back to her. She grips a gun of hers and puts it into what still stands there on rails, and in the
    // moment in which she hears that both are hers she switches the feature off, or the host goes on. Her gun is hers.
    for (const bool off : {true, false})
        for (int wait = 0; wait < 24; wait++) {
            Game g(3, {.seed = u64(wait + 1), .hub = true, .loose = 0, .keyed = 0, .enemies = 0});
            g.may_be_invisible = 5;
            World &she = g.world(1), &he = g.world(2);
            const Soul bag = g.lying(1, kBag), gun = g.lying(1, kGun), his = g.lying(2, kJunk);
            REQUIRE(g.grab(2, his));
            g.order("he has something in his hand");
            REQUIRE(g.until(1, [&] { return he.put_in_bag(0, g.thing(2, bag)); }));
            const Object* stands = nullptr;
            REQUIRE(g.until(3, [&] { return (stands = she.find_soul(bag)) && stands->stand == Object::Stand::Rails; }));
            REQUIRE(g.grab(1, gun) && she.put_in_bag(0, stands->id));
            she.mischief.slowest_build = 40;  // until the bag is made as it is now
            for (int i = 0; i < wait; i++) g.one();
            if (off) {
                g.at(1).switch_off();
                g.step(0.5);
                g.at(1).switch_on();
                g.order("the feature is on again");
            } else {
                in_the_next_scene(g, gun);
            }
            std::map<Soul, int> hers;
            she.souls(hers);
            // With the feature off she cannot hear the answer to her claim: then rather twice than not at all.
            CHECK_MSG(hers[gun] == 1 || (off && hers[gun] == 2), "%s after %d frames: she has it %d times", off ? "switched off" : "the host goes on", wait, hers[gun]);
        }
}

TEST(World_ARoundOutOfWhatSheHasJustGivenAway) {
    // Ben gets her magazine out of her hand, and the host goes on before he has heard of that: so it is still hers. In the frame before she hears of it her other hand pulls a round out of what still stands
    // there. That does not count, and she goes with all the rounds that were in it.
    int tried = 0;
    for (const bool hub : {true, false})
        for (int wait = 0; wait < 8; wait++) {
            Game g(3, {.seed = u64(wait + 1), .way = {.latency = 0.05}, .hub = hub, .loose = 0, .keyed = 0, .enemies = 0});
            g.may_be_invisible = 1.7;
            World& anna = g.world(1);
            const Soul magazine = g.lying(1, kMagazine);
            while (g.rounds(1, magazine) < 4) anna.find_soul(magazine)->rounds.push_back(g.ledger.create("one more in it"));
            REQUIRE(g.grab(1, magazine));
            g.order("she has it");
            REQUIRE(g.reach(2, magazine));
            REQUIRE(g.until(1, [&] { return g.at(1).registry->find(g.entity(magazine))->owner == 2; }));
            g.change_scene();
            for (int i = 0; i < wait; i++) g.one();
            const Object* old = anna.find_soul(magazine);
            tried += old && old->stand != Object::Stand::Live && anna.pull(1, old->id);
            REQUIRE(g.until(12, [&] { return g.everybody_in(); }));
            g.order("each round is there once");
        }
    CHECK_MSG(tried >= 4, "only %d times", tried);
}

TEST(World_OutOfABagThatHasJustGoneBack) {
    // In the hub he puts his gun into a friend's bag. That goes back at once, and he takes the gun out again. The host goes on before he has heard that the bag has gone back: by his last word that is
    // still his, and it comes along as it was written down, with the gun in it. The gun is there once, also when the bag has been made anew meanwhile, or is just being made.
    struct Who { int whose, takes; };
    for (const bool being_made : {true, false})
        for (const auto [whose, takes] : {Who{0, 1}, Who{2, 1}, Who{1, 2}}) {
            int in_his_hand = 0, in_the_bag = 0;
            for (int wait = 2; wait < 42; wait += wait < 12 ? 3 : 9) {
                Game g(3, {.seed = u64(wait), .hub = true, .loose = 0, .keyed = 0, .enemies = 0});
                g.world(takes).mischief.changes_fail = 1;
                g.may_be_invisible = 5;
                World& he = g.world(takes);
                const Soul bag = g.lying(whose, kBag), gun = g.lying(takes, kGun);
                REQUIRE(g.grab(takes, gun));
                g.order("he has it in his hand");
                g.net.way[takes].latency = wait < 12 ? 0.2 : 0.6;
                const auto owner = [&] { return int(g.at(takes).registry->find(g.entity(bag))->owner); };
                REQUIRE(he.put_in_bag(0, g.thing(takes, bag)));
                REQUIRE(g.until(3, [&] { return owner() == takes; }));
                REQUIRE(g.until(3, [&] { return owner() == whose; }));
                if (being_made) he.mischief.slowest_build = 1000;
                REQUIRE(he.take_from_bag(0, g.thing(takes, bag)));
                for (int i = 0; i < wait; i++) g.one();
                CHECK_EQ(int(g.owner(bag)), takes);
                const std::vector<int> all = in_the_next_scene(g, gun);
                CHECK_MSG(sum(all) == 1 && all[size_t(takes)] == 1, "bag of %d, he is %d, %d frames%s: the gun they have%s", whose, takes, wait, being_made ? ", it is being made" : "", told(all).c_str());
                const Object* o = he.find_soul(gun, true);
                (o && o->inside ? in_the_bag : in_his_hand)++;
            }
            CHECK_MSG(in_his_hand > 0 && in_the_bag > 0, "%d times it was in his hand, and %d times in the bag", in_his_hand, in_the_bag);
        }
}

TEST(World_AFriendHasBeenAtHerBagMeanwhile) {
    // In the hub he puts his gun into her bag and takes hers out of it, and both times the bag goes back to her. She hears nothing for a while, and then all of that
    // together with the end of the scene: she goes with the bag as it is now, and not as she has had it.
    for (const bool puts_in : {true, false})
        for (const bool takes_out : {true, false}) {
            Game g(3, {.hub = true, .loose = 0, .keyed = 0, .enemies = 0});
            World &she = g.world(1), &he = g.world(2);
            const Soul bag = g.lying(1, kBag), hers = g.lying(1, kGun), his = g.lying(2, kGun);
            REQUIRE(g.grab(1, hers));
            REQUIRE(g.until(3, [&] { return she.put_in_bag(0, g.thing(1, bag)); }));
            REQUIRE(g.grab(2, his));
            g.order("her gun is in her bag, and his in his hand");
            g.may_be_invisible = 5;
            g.outage(1, 2.8);
            g.step(0.1);
            if (puts_in) REQUIRE(g.until(1, [&] { return he.put_in_bag(0, g.thing(2, bag)); }));
            g.step(0.8);
            if (takes_out) {
                const std::vector<Thing>& in_it = he.find_soul(bag)->stored;
                const size_t which = he.find(in_it.front())->soul == hers ? 0 : 1;
                REQUIRE(he.take_from_bag(1, g.thing(2, bag), which) && g.holds(2, hers));
            }
            g.step(0.8);
            CHECK_EQ(int(g.owner(bag)), 1);
            const std::vector<int> all = in_the_next_scene(g, his);
            std::map<Soul, int> at_hers, at_his;
            she.souls(at_hers), he.souls(at_his);
            const char* how = puts_in ? takes_out ? "in and out" : "in" : takes_out ? "out" : "nothing";
            CHECK_MSG(sum(all) == 1 && all[puts_in ? 1 : 2] == 1, "%s: his they have%s", how, told(all).c_str());
            CHECK_MSG(at_hers[hers] == (takes_out ? 0 : 1) && at_his[hers] == (takes_out ? 1 : 0), "%s: hers she has %d times and he %d times", how, at_hers[hers], at_his[hers]);
        }
}

TEST(World_AFriendHasBeenAtHerMagazineMeanwhile) {
    // The same with a round: a friend pulls it out of a magazine or a revolver of hers that lies in the hub, and that goes back to her. She has pulled the same one out of what lies before
    // her. He has it, and not she, also when she hears of him and of the end of the scene together.
    for (const int takes : {0, 2})
        for (const bool gun : {false, true})
            for (const bool he_first : {false, true})
                for (const bool in_her_bag : {false, true}) {
                    Game g(3, {.hub = true, .loose = 0, .keyed = 0, .enemies = 0});
                    g.may_be_invisible = 5;
                    World &she = g.world(1), &he = g.world(takes);
                    const Soul bag = g.lying(1, kBag);
                    REQUIRE(g.grab(1, bag) && she.wear(0));
                    const Soul whole = gun ? g.revolver(1, 3) : g.lying(1, kMagazine), round = she.find_soul(whole)->rounds.back();
                    const size_t rounds = she.find_soul(whole)->rounds.size();
                    g.outage(1, 2.8);
                    g.step(0.1);
                    if (!he_first) REQUIRE(she.pull(0, g.thing(1, whole)));
                    REQUIRE(he.pull(0, g.thing(takes, whole)));
                    g.step(1.2);
                    if (he_first) REQUIRE(she.pull(0, g.thing(1, whole)));
                    g.step(0.1);
                    if (in_her_bag) REQUIRE(she.put_in_bag(0, g.thing(1, bag)));
                    g.step(0.3);
                    CHECK_EQ(int(g.owner(whole)), 1);
                    const std::vector<int> all = in_the_next_scene(g, round);
                    const std::string how = testing::format("%s, by %d, %s first, in her %s", gun ? "revolver" : "magazine", takes, he_first ? "he" : "she", in_her_bag ? "bag" : "hand");
                    CHECK_MSG(sum(all) == 1 && all[size_t(takes)] == 1, "%s: the round they have%s", how.c_str(), told(all).c_str());
                    const Object* rest = she.find_soul(whole, true);
                    CHECK_MSG(rest && rest->rounds.size() == rounds - 1, "%s: she has %d of %d rounds in it", how.c_str(), rest ? int(rest->rounds.size()) : -1, int(rounds));
                }
}

TEST(World_OutOfWhatHasEndedAlready) {
    // She hears nothing for a while, and takes a round out of a magazine that he has put into his stash meanwhile. The host goes on, and she hears of all that at
    // once. The round is in his magazine, and nowhere else.
    struct How { bool hub, in_hand; int made_by; };
    for (const auto [hub, in_hand, made_by] : {How{false, true, 0}, How{false, true, 2}, How{true, false, 0}, How{true, false, 2}}) {
        Game g(3, {.hub = hub, .loose = 0, .keyed = 0, .enemies = 0});
        g.may_be_invisible = 4;
        const Soul magazine = g.lying(made_by, kMagazine);
        World &she = g.world(1), &he = g.world(2);
        const std::vector<Soul> rounds = g.world(made_by).find_soul(magazine)->rounds;
        g.outage(1, 2.5);
        REQUIRE(g.grab(2, magazine));
        g.step(0.5);
        REQUIRE(he.put_in_stash(0));
        g.step(0.5);
        REQUIRE(g.grab(1, magazine));
        g.step(0.1);
        REQUIRE(she.eject(0));
        g.one();
        Soul out = 0;
        for (Soul s : rounds)
            if (she.find_soul(s, true)) out = s;
        REQUIRE(out != 0);
        if (in_hand) REQUIRE(g.grab(1, out, 1));
        const std::vector<int> all = in_the_next_scene(g, out);
        CHECK_MSG(sum(all) == 1 && all[2] == 1, "%s, made by %d: they have%s", hub ? "hub" : "level", made_by, told(all).c_str());
    }
}

TEST(World_PutAwayInTheDark) {
    // He has just gripped what she has in her hand when the host goes on. It is hers, and before the next scene is there she puts it into her stash.
    int away = 0;
    for (int wait = 0; wait < 10; wait++) {
        Game g(3, {.seed = u64(wait + 1), .loose = 0, .keyed = 0, .enemies = 0});
        g.may_be_invisible = 1.7;
        const Soul s = g.lying(1, kGun);
        REQUIRE(g.grab(1, s));
        g.order("she has it in her hand");
        REQUIRE(g.reach(2, s));
        for (int i = 0; i < wait; i++) g.one();
        World& she = g.world(1);
        const std::vector<int> all = in_the_next_scene(g, s, [&] {
            if (!g.at(1).registry->in_world() && g.holds(1, s)) away += she.put_in_stash(0);
        });
        CHECK_MSG(sum(all) == 1 && all[0] == 0, "%d frames: they have%s", wait, told(all).c_str());
    }
    CHECK_MSG(away > 2, "she has put it away %d times", away);
}

TEST(World_IntoAFriendsBagInTheDark) {
    // The scene is over, and before the next one is there she puts what she has into the host's bag, which stays there. He goes on without that, and she has it.
    for (const bool hub : {false, true}) {
        int put = 0;
        for (int seed = 1; seed < 8; seed++) {
            Game g(3, {.seed = u64(seed), .hub = hub, .loose = 0, .keyed = 0, .enemies = 0});
            g.may_be_invisible = 1.7;
            const Soul bag = g.lying(0, kBag), gun = g.lying(1, kGun);
            REQUIRE(g.grab(1, gun));
            g.order("she has a gun in her hand");
            World& she = g.world(1);
            const std::vector<int> all = in_the_next_scene(g, gun, [&] {
                if (const Object* o = she.find_soul(bag); o && !g.at(1).registry->in_world() && g.holds(1, gun)) put += she.put_in_bag(0, o->id);
            });
            CHECK_MSG(sum(all) == 1 && all[1] == 1, "%s: they have%s", hub ? "hub" : "level", told(all).c_str());
        }
        CHECK_MSG(put > 2, "%s: she has put it in %d times", hub ? "hub" : "level", put);
    }
}

TEST(World_IntoAFriendsBagInTheLastMoment) {
    // She has just gripped a bag of his and puts her own gun into it, or two rounds as one stack. Before the host has said that the bag is hers he goes on: it stays,
    // and she has what is hers.
    for (const bool rounds : {false, true}) {
        int stayed = 0;
        for (int wait = 0; wait < 9; wait++) {
            Game g(3, {.seed = u64(wait + 1), .loose = 0, .keyed = 0, .enemies = 0});
            g.may_be_invisible = 1.7;
            World& she = g.world(1);
            const Soul bag = g.lying(2, kBag), one = g.lying(1, rounds ? kRound : kGun), other = rounds ? g.lying(1, kRound) : 0;
            REQUIRE(g.grab(1, one));
            if (rounds) REQUIRE(g.until(1, [&] { return she.scoop(0, g.thing(1, other)); }));
            g.order("she has it in her hand, and his bag lies there");
            REQUIRE(g.grab(1, bag, 1));
            g.one();
            REQUIRE(she.put_in_bag(0, g.thing(1, bag)));
            for (int i = 0; i < wait; i++) g.one();
            const std::vector<int> all = in_the_next_scene(g, one);
            CHECK_MSG(sum(all) == 1 && all[1] == 1, "%d frames: they have%s", wait, told(all).c_str());
            std::map<Soul, int> hers;
            she.souls(hers);
            if (rounds) CHECK_MSG(hers[other] == 1, "%d frames: the other round she has %d times", wait, hers[other]);
            stayed += hers[bag] == 0;
        }
        CHECK_MSG(stayed > 1 && stayed < 9, "%d times the bag has stayed there", stayed);
    }
}

TEST(World_AHandfulWithSomebodyElsesRoundInIt) {
    // She has a round of her own in her hand and has just taken up one of his when the scene is over: whether she has got that nobody
    // will ever say. She puts both into a bag, and the game makes one stack of them. Hers goes along all the same.
    for (u64 seed = 1; seed < 12; seed++) {
        Game g(3, {.seed = seed, .hub = true});
        const Soul bag = g.lying(1, kBag), his = g.lying(2, kRound), hers = g.lying(1, kRound);
        REQUIRE(g.grab(1, hers));
        g.order("a round in her hand");
        World& anna = g.world(1);
        g.change_scene();
        REQUIRE(anna.scoop(0, g.thing(1, his)));
        REQUIRE(anna.put_in_bag(0, g.thing(1, bag)));
        REQUIRE(anna.find_soul(hers)->group != nullptr);
        const auto world = g.host().registry->world();
        REQUIRE(g.until(12, [&] { return g.everybody_in() && g.at(1).registry->world() == world; }));
        g.order("in the next scene");
        CHECK(anna.find_soul(hers) != nullptr);
    }
}

TEST(Leaving_WhatHeWasOnlyJustGettingStays) {
    // In the hub everybody takes his things with him when he goes. A thing that somebody was just handing to him is not one of them.
    for (int wait = 0; wait < 10; wait++) {
        Game g(3, {.hub = true});
        const Soul s = g.lying(2, kGun);
        REQUIRE(g.grab(2, s));
        g.order("ben holds it");
        REQUIRE(g.reach(1, s));
        for (int i = 0; i < wait; i++) g.one();
        const bool had = g.at(1).registry->find(g.id(s))->owner == 1;
        g.at(1).vanish();
        g.order("anna has gone");
        if (!had) CHECK_MSG(g.entity(s) != 0, "after %d frames", wait);
    }
}

TEST(Leaving_WhatSheHasJustGrippedIsNotGone) {
    // In the hub she grips something that lies there, and a moment later her connection is gone for good. She has it, or it has stayed with the host: that depends on whether she has heard that it is
    // hers. Both can have it when she has, and he does not know that.
    for (const int whose : {0, 2}) {
        int hers = 0, stayed = 0, twice = 0;
        for (const double latency : {0.02, 0.06})
            for (int wait = 0; wait < 20; wait++) {
                Game g(3, {.seed = u64(wait + 1), .way = {.latency = latency}, .hub = true, .loose = 0, .keyed = 0, .enemies = 0});
                g.may_be_invisible = 5;
                const Soul s = g.lying(whose, kGun);
                REQUIRE(g.grab(1, s));
                for (int i = 0; i < wait; i++) g.one();
                g.at(1).vanish();
                g.step(4);
                std::map<Soul, int> she_has, they_have;
                g.world(1).souls(she_has);
                for (int m : {0, 2}) g.world(m).souls(they_have);
                CHECK_MSG(she_has[s] + they_have[s] >= 1, "of %d, %.0f ms, %d frames: nobody has it", whose, latency * 1000, wait);
                CHECK_EQ(g.entity(s) != 0, they_have[s] == 1);
                hers += she_has[s], stayed += they_have[s], twice += she_has[s] + they_have[s] > 1;
            }
        CHECK_MSG(hers > 10 && stayed > 10 && twice < 12, "of %d: she has it %d times, the others %d times, both %d times", whose, hers, stayed, twice);
    }
    // What is hers already she can ask for again, because it lies there for everybody. That makes no difference: it goes with her.
    for (int wait = 0; wait < 20; wait++) {
        Game g(3, {.seed = u64(wait + 1), .hub = true, .loose = 0, .keyed = 0, .enemies = 0});
        const Soul s = g.lying(1, kGun);
        REQUIRE(g.grab(1, s));
        for (int i = 0; i < wait; i++) g.one();
        g.at(1).vanish();
        g.step(4);
        CHECK_MSG(g.world(1).find_soul(s, true) && !g.entity(s), "her own, %d frames: she has %s, and the others %s", wait, g.world(1).find_soul(s, true) ? "it" : "nothing", g.entity(s) ? "have it, too" : "do not");
    }
}

TEST(Bags_NothingIsSaidOfThemBeforeTheAnswer) {
    // His own bag lies there for everybody, so he has to ask for it. Only then is it said to have something in it that was a
    // thing of its own until now.
    for (int wait = 0; wait < 40; wait++) {
        Game g(2);
        const Soul bag = g.lying(1, kBag), thing = g.lying(1, kJunk);
        REQUIRE(g.grab(1, thing));
        g.step(0.3);
        for (int i = 0; i < wait; i++) g.one();
        REQUIRE(g.world(1).put_in_bag(0, g.thing(1, bag)));
        g.order("in the bag");
    }
}

TEST(Bags_WhatIsInOneThatTheGameDestroysIsGone) {
    // The gate takes the belt that he wears, the recycler a bag. The game leaves behind what was in there, out of everybody's
    // reach: it does not come up again for anybody, and what the others saw in his holster is gone as well.
    for (int machine = 0; machine < 2; machine++) {
        Game g(2);
        World& w = g.world(machine);
        const Soul bag = g.lying(machine, kBag), belt = g.lying(machine, kBelt), knife = g.lying(machine, kJunk), sight = g.lying(machine, kSight);
        REQUIRE(g.grab(machine, knife));
        g.step(0.3);
        REQUIRE(w.put_in_bag(0, g.thing(machine, bag)));
        g.order("a knife is in the bag");
        REQUIRE(g.grab(machine, belt) && w.wear(0));
        g.step(0.3);
        REQUIRE(g.grab(machine, sight));
        g.step(0.3);
        w.take_away(g.thing(machine, sight));
        w.find_soul(sight)->inside = g.thing(machine, belt);
        w.find_soul(belt)->stored.push_back(g.thing(machine, sight));
        g.order("a sight hangs on the belt that he wears");
        CHECK(g.place(sight).kind == Place::Kind::Slot);
        w.use_up(g.thing(machine, bag), "recycled");
        w.use_up(g.thing(machine, belt), "taken by the gate");
        g.order("all of it is gone");
        for (Soul s : {bag, belt, knife, sight}) CHECK(!g.entity(s));
    }
}

TEST(Bags_AHandfulGoesInAtOnce) {
    // One round was in his hand and the other one lay there, for everybody. He has gathered it and put both away at once, so
    // nobody has asked for the second one yet. It is his, but not before the host has said so.
    for (int machine = 0; machine < 2; machine++)
        for (u64 seed = 1; seed < 9; seed++) {
            Game g(2, {.seed = seed});
            World& w = g.world(machine);
            const Soul bag = g.lying(machine, kBag), one = g.lying(machine, kRound), other = g.lying(machine, kRound);
            REQUIRE(g.grab(machine, seed % 2 ? one : other));
            g.step(0.5);
            REQUIRE(w.scoop(0, g.thing(machine, seed % 2 ? other : one)));
            REQUIRE(w.put_in_bag(0, g.thing(machine, bag)));
            g.order("both are in the bag");
            CHECK_EQ(w.find_soul(bag)->stored.size(), 1u);
            CHECK(g.place(bag).kind == Place::Kind::Free);
            CHECK(!g.entity(one) && !g.entity(other));
            // The other one takes them out again.
            REQUIRE(g.world(1 - machine).take_from_bag(1, g.thing(1 - machine, bag)));
            g.order("both are in his hand");
            CHECK_EQ(g.world(1 - machine).in_hand(1).size(), 2u);
        }
}

TEST(Bags_APouchGoesIntoAHolsterWithSomethingUndecidedInIt) {
    // He puts what he has just gripped into a pouch of his and that into his holster. But a friend was faster, and the host takes the pouch out of the holster before he can have
    // heard of either: in there is what has been his, and nothing else.
    int taken = 0;
    for (int wait = 0; wait < 12; wait++) {
        Game g(3, {.seed = u64(wait + 1), .loose = 0, .keyed = 0, .enemies = 0});
        for (int m = 0; m < 3; m++) g.world(m).pouches = true;
        World& he = g.world(2);
        const Soul pouch = g.lying(2, kBag), gun = g.lying(1, kGun);
        REQUIRE(g.grab(2, pouch, 1));
        g.order("he has a pouch in his hand");
        for (int p : {1, 2}) g.net.way[p].latency = p == 1 ? 0.005 : 0.08;
        REQUIRE(g.grab(1, gun) && g.grab(2, gun));
        g.one();
        REQUIRE(he.put_in_bag(0, g.thing(2, pouch)) && he.store(1, 0));
        for (int i = 0; i < wait; i++) g.one();
        taken += g.reach(0, pouch);
        g.order("everybody has what is his");
        std::map<Soul, int> all;
        for (int m = 0; m < 3; m++) g.world(m).souls(all);
        CHECK_MSG(all[gun] == 1 && g.holds(1, gun), "%d frames: the gun is there %d times", wait, all[gun]);
    }
    CHECK_MSG(taken > 3, "the host has taken the pouch %d times", taken);
}

TEST(Bags_AnOldOneIsReplacedWhileIEmptyIt) {
    // Ben has no picture of the bag that anna holds, so he sees his old object of it. She gives it to him, with something new
    // in it. While the new one is being made he takes something out of the old one: that is in the new one as well.
    int tried = 0;
    for (u64 seed = 1; seed < 12; seed++) {
        Game g(3, {.seed = seed, .enemies = 0});
        World& ben = g.world(2);
        const Soul bag = g.lying(1, kBag), first = g.lying(1, kJunk), second = g.lying(1, kSight);
        const auto put_in = [&](Soul s) {
            REQUIRE(g.grab(1, s));
            g.step(0.3);
            REQUIRE(g.world(1).put_in_bag(0, g.thing(1, bag)));
            g.step(0.2);
        };
        put_in(first);
        g.order("one thing in it");
        ben.mischief.ghost_fails = 1;
        REQUIRE(g.grab(1, bag, 1));
        g.step(1);
        ben.mischief.slowest_build = 100;
        put_in(second);
        REQUIRE(g.reach(2, bag, 0));
        const EntityId id = g.id(bag);
        REQUIRE(g.until(1, [&] { return g.at(2).registry->find(id)->owner == 2; }));
        const Object* old = ben.find_soul(bag);
        if (!old || old->stored.size() != 1 || g.at(2).core->stand_of(id).as == Standing::As::Live) continue;  // the new one was there already
        tried++;
        REQUIRE(ben.take_from_bag(1, old->id));
        g.one();
        CHECK(!ben.holds(1));  // at once: nobody has a thing in his hand that is not there
        g.order("two things, each of them once");
        CHECK_EQ(ben.find_soul(bag)->stored.size(), size_t(2));
    }
    CHECK_MSG(tried >= 3, "only %d times", tried);
}

TEST(Bags_WhatGoesInIsInThereForEverybody) {
    // There is no moment in which a thing is neither an item nor in the bag: its owner can vanish at any time.
    Game g(2);
    const Soul bag = g.lying(0, kBag), thing = g.lying(1, kJunk);
    REQUIRE(g.grab(1, thing));
    g.step(0.4);
    REQUIRE(g.world(1).put_in_bag(0, g.thing(1, bag)));
    REQUIRE(g.until(2, [&] { return g.entity(thing) == 0; }));
    std::map<Soul, int> in_it;
    Content c;
    const rep::Entity* e = g.host().registry->find(g.id(bag));
    REQUIRE(e && read(e->state(game::item_state::kContent), e->id, c));
    World::count_souls(c.payload, in_it);
    CHECK_EQ(in_it[thing], 1);
    g.order("in the bag");
    g.at(1).vanish();
    g.order("and still there without anna");
    CHECK_EQ(g.world(0).find_soul(bag)->stored.size(), size_t(1));
}

TEST(Host_DoesNotGiveAwayWhatIsHeld) {
    // The players' machines know the rules. The host does not rely on it.
    Game g(3);
    const Soul held = g.lying(1, kGun), stored = g.lying(1, kGun), gun = g.lying(1, kGun), magazine = g.lying(1, kMagazine);
    REQUIRE(g.grab(1, stored));
    g.step(0.3);
    REQUIRE(g.world(1).store(0, 2) && g.grab(1, gun, 1) && g.grab(1, magazine));
    g.step(0.4);
    REQUIRE(g.world(1).join(0, g.thing(1, gun)));
    g.world(1).release(0);
    g.world(1).release(1);
    REQUIRE(g.grab(1, held));
    g.order("one held, one in the holster, one with a magazine");
    rep::Replicator& ben = *g.at(2).registry;
    const auto claims = [&](std::vector<Soul> things, Why why) {
        std::vector<EntityId> ids;
        for (Soul s : things) ids.push_back(g.id(s));
        std::vector<u8> args;
        write(args, ClaimArgs{why});
        const u64 refused = ben.stats().refused;
        REQUIRE(ben.claim(ids, args));
        g.step(0.3);
        const bool his = g.owner(things.front()) == 2;
        CHECK_EQ(his, ben.stats().refused == refused);
        return his;
    };
    CHECK(!claims({held}, Why::Grab));
    CHECK(!claims({stored}, Why::Touch));
    CHECK(!claims({gun}, Why::Grab));      // the magazine belongs to it
    CHECK(!claims({magazine}, Why::Grab));
    CHECK(claims({gun, magazine}, Why::Grab));
    g.order("he has got what lay there");
}

// ---- enemies

TEST(Enemies_PickUpWhatAGuestHasLeft) {
    Game g(2, {.enemies = 1});
    const Soul s = g.lying(1, kGun);
    REQUIRE(g.owner(s) == 1);
    const EntityId enemy = g.enemies.front();
    World& w = g.world(0);
    w.enemy_takes(g.thing(0, s), enemy);
    CHECK(g.host().core->with_enemy(g.thing(0, s), enemy, Place::Kind::EnemyHand, 0, {}));
    CHECK(w.find_soul(s)->stand == Object::Stand::Live);  // he can shoot with it at once
    g.order("an enemy has it");
    CHECK_EQ(int(g.owner(s)), 0);
    CHECK(g.place(s).kind == Place::Kind::EnemyHand && g.place(s).of == enemy);
    // Anna takes it back.
    REQUIRE(g.reach(1, s));
    g.order("anna has it");
    CHECK(g.holds(1, s));
    // What she holds he cannot have.
    CHECK(!g.host().core->with_enemy(g.thing(0, s), enemy, Place::Kind::EnemyHand, 0, {}));
    g.world(1).release(0);
    g.order("it lies there again");
    w.enemy_takes(g.thing(0, s), enemy);
    REQUIRE(g.host().core->with_enemy(g.thing(0, s), enemy, Place::Kind::EnemyHand, 0, {}));
    g.step(0.5);
    g.host().core->let_go(g.thing(0, s));
    w.enemy_drops(g.thing(0, s));
    g.order("he has dropped it");
    CHECK(g.place(s).kind == Place::Kind::Free);
}

TEST(Enemies_WhatSticksInOneDoesNotPushHim) {
    // A blade that is left in an enemy stands inside of his body on all machines, and there it is moved by the mod. If it were solid the
    // engine would throw him across the room. Everybody can pull it out all the same, and then it is a thing like any other.
    for (int owner = 0; owner < 3; owner++) {
        Game g(3, {.enemies = 1});
        const Soul knife = g.lying(owner, kJunk);
        REQUIRE(g.grab(owner, knife));
        g.step(0.3);
        REQUIRE(g.world(owner).stab(0, g.enemies.front()));
        g.order("it sticks in him");
        CHECK(g.place(knife).kind == Place::Kind::Free);
        const int other = (owner + 1) % 3;
        for (int i = 0; i < 3; i++) CHECK_EQ(g.world(i).find_soul(knife)->soft, i != owner);
        REQUIRE(g.grab(other, knife));
        g.step(0.3);
        CHECK(!g.world(other).find_soul(knife)->soft);
        g.world(other).release(0);
        g.order("somebody has pulled it out");
        for (int i = 0; i < 3; i++) CHECK(!g.world(i).find_soul(knife)->soft);
        // And whoever has left it there goes away.
        REQUIRE(g.grab(1, knife));
        g.step(0.3);
        REQUIRE(g.world(1).stab(0, g.enemies.front()));
        g.order("it sticks in him again");
        g.at(1).vanish();
        g.order("she is gone");
    }
}

TEST(Enemies_WhatSticksInAStranger) {
    // Ben has not found this merchant, so he does not stand at his. The knife of somebody else goes with what ben sees of that one, and is gone when it is in him: it
    // would hang in the air, and ben could pull it out. When it is out it is a thing like any other.
    for (int owner = 0; owner < 2; owner++)
        for (const bool from_the_floor : {false, true}) {
            Game g(3, {.enemies = 2});
            const EntityId him = g.enemies.front(), guard = g.enemies.back();
            for (int i = 0; i < 3; i++) g.world(i).persons = {him};
            g.world(2).strangers = {him};
            const Soul knife = g.lying(owner, kJunk);
            g.order("it lies there");
            const EntityId id = g.id(knife);
            const auto ben_sees = [&] { return g.world(2).pictures(knife); };
            CHECK(ben_sees() == 1);
            REQUIRE(g.grab(owner, knife));
            g.step(0.5);
            CHECK(ben_sees() == 1);
            REQUIRE(g.world(owner).stab(0, him));
            g.order("it sticks in him");
            CHECK(ben_sees() == 0 && !g.world(2).has_handle(id) && !g.reach(2, knife));
            CHECK(g.world(1 - owner).pictures(knife) == 1);
            if (from_the_floor) {
                // Also for ben when he comes only now.
                g.at(2).vanish();
                g.step(1);
                g.join(2);
                g.world(2).persons = g.world(2).strangers = {him};
                g.order("ben is back");
                CHECK(ben_sees() == 0 && !g.world(2).has_handle(id));
            }
            REQUIRE(g.grab(1 - owner, knife));
            g.step(0.5);
            CHECK(ben_sees() == 1);
            REQUIRE(g.world(1 - owner).stab(0, guard));
            g.order("and now in a guard");
            CHECK(ben_sees() == 1);
            g.world(2).release(0);  // what he has brought along
            REQUIRE(g.grab(2, knife));
            g.step(0.5);
            g.order("ben has it");
        }
}

TEST(Enemies_WhereAFriendsHandIsAtAStranger) {
    // Somebody holds on to a knife that sticks in a merchant whom ben has not found, and that one walks. Ben sees the hand and not the knife, and the hand is told by where the
    // knife is: so ben has to know that, while it sticks and while it comes out.
    for (int owner = 0; owner < 2; owner++) {
        Game g(3, {.enemies = 2});
        const EntityId him = g.enemies.front();
        for (int i = 0; i < 3; i++) g.world(i).persons = {him};
        g.world(2).strangers = {him};
        const Soul knife = g.lying(owner, kJunk);
        g.order("it lies there");
        const EntityId id = g.id(knife);
        REQUIRE(g.grab(owner, knife));
        g.step(0.5);
        const auto beside = [&] {
            Pose there;
            const Object* real = g.at(owner).of(id);
            return g.at(2).core->pose_of(id, there) && real ? distance(there.p, real->pose.p) : 1e9f;
        };
        CHECK_MSG(beside() < 0.4f, "in the hand %.2f m beside it", double(beside()));
        REQUIRE(g.world(owner).stab(0, him));
        float most = 0;
        for (int i = 0; i < 200; i++) g.one(), most = std::max(most, i > 40 ? beside() : 0);
        CHECK_MSG(most < 0.4f, "in him %.2f m beside it", double(most));
        CHECK(g.world(2).pictures(knife) == 0);
        REQUIRE(g.grab(owner, knife));
        for (int i = 0; i < 60; i++) g.one(), most = std::max(most, i > 20 ? beside() : 0);  // in here it is in his hand at once
        CHECK_MSG(most < 0.4f, "coming out of him %.2f m beside it", double(most));
        CHECK(g.world(2).pictures(knife) == 1);
    }
}

TEST(Enemies_WhatSticksInOneWhomNobodyElseHas) {
    // A guest has found somebody whom the host has not. He is no entity, and stands at the guest's alone: what sticks in him would stand in the air for all others, and they
    // could take it out of him.
    for (int owner = 0; owner < 2; owner++)
        for (const bool leaves : {false, true}) {
            if (leaves && owner == 0) continue;
            Game g(3, {.enemies = 1});
            const Soul knife = g.lying(owner, kJunk);
            g.order("it lies there");
            const EntityId id = g.id(knife);
            REQUIRE(g.grab(owner, knife));
            g.step(0.5);
            REQUIRE(g.world(owner).stab(0, World::kMyOwn));
            g.order("it sticks in his own one");
            for (int i = 0; i < 3; i++) {
                if (i == owner) continue;
                CHECK_MSG(g.world(i).pictures(knife) == 0 && !g.world(i).has_handle(id) && !g.reach(i, knife), "%d", i);
                Pose there;
                CHECK(g.at(i).core->pose_of(id, there) && distance(there.p, g.at(owner).of(id)->pose.p) < 0.4f);
            }
            if (leaves) {
                // It is the host's now, and falls from where it was.
                const Vec3 was = g.at(owner).of(id)->pose.p;
                g.at(owner).vanish();
                g.step(8);
                const Object* now = g.at(0).of(id);
                CHECK(now && distance(Vec3{now->pose.p.x, 0, now->pose.p.z}, Vec3{was.x, 0, was.z}) < 0.5f && g.world(2).pictures(knife) == 1);
                continue;
            }
            REQUIRE(g.grab(owner, knife));
            g.step(0.5);
            for (int i = 0; i < 3; i++) CHECK(g.world(i).pictures(knife) == 1);
            g.world(owner).release(0);
            g.order("it lies there again");
            REQUIRE(g.grab(2, knife));
            g.step(0.5);
            g.order("ben has it");
        }
}

TEST(Enemies_WhatHasStoodInTheSceneSticksInAStranger) {
    // Every machine makes this knife for itself. Anna has left hers in somebody who is not at ben's, and then ben comes, whose scene has it where it has stood at first: it is the same one, so he does not
    // find it there.
    for (const bool her_own : {false, true}) {
        Game g(3, {.enemies = 1});
        const EntityId him = g.enemies.front();
        const Soul knife = g.key_souls.at(g.key(0));
        REQUIRE(g.grab(1, knife));
        g.step(0.5);
        for (int i = 0; i < 3; i++) g.world(i).persons = {him};
        g.world(2).strangers = {him};
        REQUIRE(g.world(1).stab(0, her_own ? World::kMyOwn : him));
        g.order("it sticks in him");
        g.at(2).vanish();
        g.step(1);
        g.join(2);
        g.world(2).persons = g.world(2).strangers = {him};
        g.order("ben is back");
        const Object* his = g.world(2).find_soul(knife);
        CHECK(g.world(2).pictures(knife) == 0 && !g.world(2).has_handle(g.id(knife)) && (!his || his->stand == Object::Stand::Parked));
        REQUIRE(g.grab(1, knife));
        g.step(0.5);
        g.world(1).release(0);
        g.order("it lies there again");
        CHECK(g.world(2).pictures(knife) == 1);
        g.world(2).release(0);  // what he has brought along
        REQUIRE(g.grab(2, knife));
        g.step(0.5);
        g.order("ben has it");
    }
}

TEST(Enemies_GetTheirFirstWeaponAtOnce) {
    // It is made and put into his hand in one go, and nobody asks twice.
    Game g(2, {.enemies = 1});
    World& w = g.world(0);
    for (int frames = 0; frames < 30; frames++) {
        const Thing t = w.make(kGun, {0, 1, 0}, Origin::Play, 0, g.ledger.create("a first weapon")).id;
        for (int i = 0; i < frames; i++) g.one();
        CHECK_MSG(g.host().core->secure(t), "%d frames after it was made", frames);
        w.enemy_takes(t, g.enemies.front());
        CHECK(g.host().core->with_enemy(t, g.enemies.front(), Place::Kind::EnemyHand, 0, {}));
        g.one();
    }
    g.order("he has a lot of them");
    // A guest, too, may use at once what he has only just made.
    const Thing hers = g.make(1, kRound);
    CHECK(g.at(1).core->secure(hers));
    g.one();
    CHECK(g.at(1).core->secure(hers));
    g.order("and hers");
}

TEST(Enemies_WhatTheyHaveIsSentAsSeldomAsTheyAre) {
    Game g(2, {.enemies = 1});
    Soul s = 0;
    for (auto& [id, o] : g.world(0).objects())
        if (o->enemy) s = o->soul;
    REQUIRE(s != 0);
    const EntityId id = g.id(s);
    int changes = 0;
    double last = g.at(1).registry->find(id)->stream_time(game::item_stream::kPose);
    for (const double end = g.now + 4; g.now < end;) {
        g.one();
        const double t = g.at(1).registry->find(id)->stream_time(game::item_stream::kPose);
        changes += t != last;
        last = t;
    }
    CHECK_MSG(changes <= 40 && changes >= 30, "%d samples in 4 seconds, of 36 that are taken of him", changes);
}

TEST(Enemies_ClothesGoToWhoHasPulledThemOff) {
    Game g(2, {.enemies = 1});
    REQUIRE(!g.world(1).holds(0) && !g.world(0).holds(1));
    g.strip(1, 0);
    g.order("anna has pulled at something");
    REQUIRE(g.world(1).holds(0));
    CHECK_EQ(int(g.world(1).find(g.world(1).in_hand(0).front())->def), int(kJunk));
    // She has let go before it was there: it lies on the ground.
    g.world(1).release(0);
    g.order("dropped");
    g.strip(1, 0);
    g.step(0.03);
    g.world(1).release(0);
    g.order("too early");
    CHECK(!g.world(1).holds(0));
    g.strip(0, 1);
    g.order("the host has done it himself");
    CHECK(g.world(0).holds(1));
}

// ---- explosions

TEST(Explosions_AreSeenWhereTheThingWas) {
    // Ben hears that anna's grenade has gone off, and shows it a moment later. Until then he sees the grenade.
    Game g(3, {.enemies = 0});
    for (bool held : {false, true}) {
        const Soul s = g.lying(1, kJunk);
        if (held) REQUIRE(g.grab(1, s));
        g.order("it is there");
        const EntityId id = g.id(s);
        g.at(2).core->keep_shown(id);
        g.world(1).use_up(g.thing(1, s), "exploded");
        REQUIRE(g.until(1, [&] { return g.at(2).registry->find(id) == nullptr; }));
        CHECK_EQ(g.world(0).pictures(s), 0);
        for (int i = 0; i < 30; i++) {
            g.one();
            CHECK_EQ(g.world(2).pictures(s), 1);
        }
        Pose at;
        CHECK(g.at(2).core->pose_of(id, at));
        CHECK_EQ(g.at(2).core->stand_of(id).as == Standing::As::OnRails, !held);
        CHECK_EQ(g.at(2).core->picture_of(id) != nullptr, held);
        g.at(2).core->used_up(id);
        CHECK_EQ(g.world(2).pictures(s), 0);
        CHECK(!g.at(2).core->pose_of(id, at));
        g.order("gone");
    }
}

TEST(Explosions_ThatAreNeverShownLeaveNothing) {
    Game g(2, {.enemies = 0});
    const Soul s = g.lying(1, kJunk);
    const EntityId id = g.id(s);
    g.host().core->keep_shown(id);
    g.world(1).use_up(g.thing(1, s), "exploded");
    g.step(1);
    CHECK_EQ(g.world(0).pictures(s), 1);
    // Nobody can take what is only still seen.
    REQUIRE(g.grab(0, s));
    g.one();
    CHECK(!g.world(0).holds(0));
    g.step(1.5);
    CHECK_EQ(g.world(0).pictures(s), 0);
    g.order("nothing is left");
}

TEST(Explosions_NothingComesOutOfWhatIsStillSeen) {
    // Ben has no picture of what anna holds, so he sees his old object of it, until the explosion is shown and a moment longer.
    int tried = 0;
    for (u64 seed = 1; seed < 9; seed++) {
        Game g(3, {.seed = seed});
        g.world(2).mischief.ghost_fails = 1;
        const Soul magazine = g.lying(1, kMagazine);
        const EntityId id = g.id(magazine);
        REQUIRE(g.grab(1, magazine));
        g.step(0.5);
        g.at(1).explode(g.thing(1, magazine));
        REQUIRE(g.until(1, [&] { return !g.at(2).registry->find(id); }));
        tried += g.world(2).find_soul(magazine) && g.world(2).pull(0, g.thing(2, magazine));
        g.order("it is gone with all that was in it");
    }
    CHECK_MSG(tried > 0, "it was gone at once every time");
}

TEST(Explosions_OfWhatWasNotHisDoNotCount) {
    // Somebody has blown up what turned out to belong to somebody else: it is still there, and it is seen again.
    Game g(2, {.enemies = 0});
    const Soul s = g.lying(1, kJunk);
    g.may_be_invisible = 5.2;
    g.host().core->used_up(g.id(s));
    CHECK_EQ(g.world(0).pictures(s), 0);
    g.step(6);
    g.order("it is there");
    CHECK_EQ(g.world(0).pictures(s), 1);
}

// ---- things that every machine has

TEST(Keyed_AnotherKey) {
    Game g(2, {.keyed = 1});
    const u64 first = g.key(0), second = 12345;
    const Thing t = g.host().core->find_keyed(first);
    REQUIRE(t && g.at(1).core->find_keyed(first));
    g.host().core->keyed(t, second);
    g.order("it has another key");
    CHECK_EQ(g.host().core->find_keyed(second), t);
    CHECK_EQ(g.host().core->find_keyed(first), Thing(0));
    CHECK(g.at(1).core->entity_with_key(second) == g.host().core->entity_of(t));
    CHECK(g.at(1).core->find_keyed(second) != 0 && g.at(1).core->find_keyed(first) == 0);
}

TEST(Rails_WhatTheGameLetsGoOfStaysOnThem) {
    Game g(2);
    const Soul s = g.lying(0, kJunk);
    Object& o = *g.world(1).find_soul(s);
    const Pose was = o.pose;
    for (int i = 0; i < 20; i++) {
        o.loose = true;
        g.one();
    }
    g.one();
    CHECK(!o.loose);
    CHECK_MSG(distance(o.pose.p, was.p) < 0.01f, "%.3f m", double(distance(o.pose.p, was.p)));
    g.order("nothing has moved");
}

// ---- what other features ask

TEST(Asked_CarriedByMe) {
    Game g(2, {.enemies = 0});
    Core& core = *g.at(1).core;
    World& w = g.world(1);
    const Soul held = g.lying(1, kGun), stored = g.lying(1, kMagazine), belt = g.lying(1, kBelt), bag = g.lying(1, kBag), in_bag = g.lying(1, kJunk), his = g.lying(0, kJunk);
    const auto carried = [&](Soul s) { return core.carried_by_me(g.thing(1, s)); };
    for (Soul s : {held, stored, belt, bag, his}) CHECK(!carried(s));
    REQUIRE(g.grab(1, in_bag));
    g.step(0.2);
    REQUIRE(w.put_in_bag(0, g.thing(1, bag)));
    g.step(0.3);
    CHECK(!carried(in_bag));   // the bag lies there
    REQUIRE(g.grab(1, bag, 1));
    CHECK(carried(in_bag) && carried(bag));
    REQUIRE(g.grab(1, stored));
    g.step(0.2);
    REQUIRE(w.store(0, 2));
    REQUIRE(g.grab(1, belt));
    g.step(0.2);
    REQUIRE(w.wear(0));
    REQUIRE(g.grab(1, held));
    CHECK(carried(held) && carried(stored) && carried(belt) && !carried(his));
    g.step(0.3);
    CHECK(carried(held) && carried(stored) && carried(belt) && carried(in_bag));
    g.order("all of it");
}

TEST(Asked_IsItAnItem) {
    Game g(2);
    World& w = g.world(1);
    const Soul s = g.lying(0, kJunk);
    CHECK(g.at(1).core->is_item(g.thing(1, s)));
    const Thing priv = w.make(kGun, {0, 1, 0}, Origin::Private, 0, g.ledger.create("of a shop")).id;
    const Thing nothing = w.make(kGun, {0, 1, 0}, Origin::Nothing, 0, 0).id;
    g.step(0.2);
    CHECK(g.at(1).core->is_item(priv));
    CHECK(!g.at(1).core->is_item(nothing));
    CHECK_EQ(g.at(1).core->entity_of(priv), EntityId(0));
    // Bought.
    g.at(1).core->release(priv);
    g.step(0.5);
    CHECK(g.at(1).core->entity_of(priv) != 0);
    w.use_up(nothing, "warm-up");
    g.order("sold");
}

TEST(Asked_WhoseDeedIsIt) {
    Game g(2);
    const Soul s = g.lying(0, kGun);
    Core& core = *g.at(1).core;
    g.step(0.5);
    CHECK(!core.settling(g.thing(1, s)));
    REQUIRE(g.grab(1, s));
    g.one();
    CHECK(!core.settling(g.thing(1, s)));  // it lay here, and what it does now my player does
    g.step(0.3);
    REQUIRE(g.grab(0, s) == false);
    g.world(1).release(0);
    // On the other machine it comes back out of nothing.
    REQUIRE(g.until(2, [&] { return g.world(0).find_soul(s)->stand == Object::Stand::Rails; }));
    CHECK(g.host().core->settling(g.thing(0, s)));
    g.step(0.5);
    CHECK(!g.host().core->settling(g.thing(0, s)));
    g.order("it lies there");
}

TEST(Session_AloneNothingIsRemembered) {
    Ledger ledger;
    World w(1, ledger, "alone");
    Core core(w);
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end;) {
            now += 1.0 / 72;
            core.update(now);
            core.work();
            w.step(now, 1.0 / 72);
            core.late(now);
        }
    };
    std::vector<Thing> all;
    for (int i = 0; i < 50; i++) all.push_back(w.make(kRound, {0, 1, 0}, Origin::Play, 0, ledger.create("round")).id);
    run(0.1);
    for (Thing t : all) CHECK(core.is_item(t) && core.mine(t) && core.secure(t));
    for (Thing t : all) w.use_up(t, "fired");
    run(3);
    for (Thing t : all) CHECK(!core.is_item(t));
}

TEST(Take_OutOfASlotWhatIsSomebodyElsesByNow) {
    // He has pushed a card into a slot, and while it is in there somebody else gets it. The slot does not know that: it puts what stands here for the card
    // into his hand, when all that is to be seen of it is a picture in the hand of the other one. It does not stay hanging before the slot.
    Game g(3, {.enemies = 0});
    const Soul s = g.lying(2, kJunk);
    REQUIRE(g.grab(2, s));
    g.order("ben has a card");
    const Thing card = g.world(2).into_a_slot(0);
    g.step(0.5);
    REQUIRE(g.grab(1, s));
    g.step(0.5);
    REQUIRE(g.world(1).store(0, 0));
    g.order("anna has it in her holster");
    g.world(2).out_of_the_slot(0, card);
    g.order("nothing is left of it with him");
    CHECK(g.place(s).kind == Place::Kind::Slot && int(g.owner(s)) == 1 && !g.world(2).holds(0));
}

TEST(World_AGiftIsUnderWayWhenTheHostGoesOn) {
    // One grips what the other one has in his hand, and before he has it the host goes on. One of them has it in the next scene: in his hand, or, when the one who has given it away has his hands full again, where there
    // is room on him. Also when it is not any more what is written of it, when something was joined to it just before, and when it cannot be made at the first try.
    enum class How { AsItWas, Changed, HandsFullAgain, JoinedToIt, HardToMake };
    for (const bool hub : {false, true})
        for (const auto [gives, gets] : {std::pair{0, 1}, std::pair{1, 0}, std::pair{1, 2}})
            for (const How how_ : {How::AsItWas, How::Changed, How::HandsFullAgain, How::JoinedToIt, How::HardToMake}) {
                int kept = 0, got = 0;
                for (int wait = (int(how_) + hub) % 3; wait < 24; wait += 3) {
                    Game g(3, {.seed = u64(wait + 1), .hub = hub, .loose = 0, .keyed = 0, .enemies = 0});
                    g.may_be_invisible = 1.7;
                    World &he = g.world(gives), &she = g.world(gets);
                    const Soul s = g.lying(gives, kGun), other = g.lying(gives, kJunk), one_more = g.lying(gives, kJunk), magazine = g.lying(gives, kMagazine);
                    REQUIRE(g.grab(gives, s, 1));
                    if (how_ == How::HandsFullAgain) REQUIRE(g.grab(gives, other));
                    if (how_ == How::JoinedToIt) REQUIRE(g.grab(gives, magazine));
                    g.order("he has it");
                    // Then nobody has a real one that is as it should be, and it has to be made in that very moment.
                    if (how_ == How::Changed || how_ == How::HardToMake) REQUIRE(he.toggle_laser(g.thing(gives, s)));
                    she.mischief.slowest_build = 1000;
                    if (how_ == How::JoinedToIt) REQUIRE(he.join(0, g.thing(gives, s)));
                    REQUIRE(g.reach(gets, s));
                    for (int i = 0; i < wait; i++) {
                        g.one();
                        if (how_ == How::HandsFullAgain && !he.holds(1)) g.grab(gives, one_more, 1);
                    }
                    if (how_ == How::HardToMake) he.mischief.build_fails = she.mischief.build_fails = 1;
                    const std::vector<int> all = in_the_next_scene(g, s, [&] {
                        for (int m : {gives, gets})
                            if (g.at(m).registry->world() == g.host().registry->world()) g.world(m).mischief.build_fails = 0;
                    });
                    const std::string how = testing::format("%s, from %d to %d, %d frames, %d: they have%s", hub ? "hub" : "level", gives, gets, wait, int(how_), told(all).c_str());
                    CHECK_MSG(sum(all) == 1 && all[size_t(gives)] + all[size_t(gets)] == 1, "%s", how.c_str());
                    if (how_ != How::HandsFullAgain) CHECK_MSG(g.holds(gives, s) || g.holds(gets, s), "%s, but not in a hand", how.c_str());
                    if (how_ == How::JoinedToIt) {
                        std::map<Soul, int> everything;
                        for (int m = 0; m < 3; m++) g.world(m).souls(everything);
                        CHECK_MSG(everything[magazine] == 1, "%s, and the magazine is there %d times", how.c_str(), everything[magazine]);
                    }
                    kept += all[size_t(gives)], got += all[size_t(gets)];
                }
                CHECK_MSG(kept > 0 && got > 0, "%d: %d times he has kept it, and %d times the other one has got it", int(how_), kept, got);
            }
}

// ---- what is locked to a holster

namespace {
/// This one has a new thing of this kind in his holster, and has locked it.
Soul locked_thing(Game& g, int machine, u16 def, int slot = 0) {
    const Soul s = g.lying(machine, def);
    REQUIRE(g.grab(machine, s, 1) && g.world(machine).store(1, slot) && g.world(machine).lock(slot));
    g.order("it is in his holster, and locked");
    CHECK(g.place(s).locked() && int(g.place(s).tied.who) == machine);
    return s;
}
bool home(Game& g, Soul s, int machine, int slot = 0) {
    const Object* o = g.world(machine).find_soul(s, true);
    return o && g.world(machine).in_slot(slot) == o->id && o->tied == slot && g.place(s).locked() && int(g.owner(s)) == machine;
}
/// He tries everything by which one gets hold of a thing, with this one and with what is joined to it. Nothing comes of it, and nobody else hears of it.
void nobody_gets(Game& g, int who, Soul s, const std::string& when) {
    World& w = g.world(who);
    Core& core = *g.at(who).core;
    const EntityId lead = g.id(s);
    std::vector<EntityId> all;
    g.at(who).registry->each(game::kItem, [&](rep::Entity& e) {
        Place p;
        read(e.state(game::item_state::kPlace), p);
        if (e.id == lead || (p.kind == Place::Kind::Part && p.of == lead)) all.push_back(e.id);
    });
    REQUIRE_MSG(!all.empty(), "%s: %d knows nothing of it", when.c_str(), who);
    for (EntityId e : all) {
        const PeerId owner = g.at(who).registry->find(e)->owner;
        CHECK_MSG(!w.has_handle(e) && !w.grab_handle(0, e), "%s: %d can grip entity %u in the hand or the holster of another one", when.c_str(), who, e);
        const Core::Stand here = core.stand_of(e);
        CHECK_MSG(here.as != Standing::As::Live, "%s: %d has entity %u", when.c_str(), who, e);
        if (here.thing) {
            bool ours = true;
            core.take_first({here.thing}, [&](bool yes) { ours = yes; });
            CHECK_MSG(!w.grab(0, here.thing) && !core.secure(here.thing) && !core.wake(here.thing) && !ours, "%s: %d gets %s", when.c_str(), who, w.describe(here.thing).c_str());
            if (who == rep::kHost && !g.enemies.empty()) CHECK_MSG(!core.with_enemy(here.thing, g.enemies.front(), Place::Kind::EnemyHand, 1, {}), "%s: an enemy gets it", when.c_str());
        }
        CHECK_MSG(g.at(who).registry->find(e)->owner == owner, "%s: %d has claimed entity %u", when.c_str(), who, e);
    }
}
/// There is only a picture of it, whatever stands behind that.
void only_a_picture(Game& g, int who, Soul s, const std::string& when) {
    CHECK_MSG(g.world(who).seen()[s].rails == 0 && g.at(who).core->stand_of(g.id(s)).as != Standing::As::OnRails, "%s: for %d it lies there: %s", when.c_str(), who, g.look_at(who, s).c_str());
}
struct Two { int has, other; };
constexpr Two kWho[] = {{0, 1}, {1, 0}, {1, 2}};
}  // namespace

TEST(Locked_NobodyElseGetsIt) {
    // Not out of her holster, not out of her hands, not on its way back, not where she has laid it down for a moment, and nothing that is on it. For the others it is a picture all the
    // time, and nobody makes anything for it.
    for (const bool hub : {false, true})
        for (const int has : {0, 1})
            for (const double latency : {0.0025, 0.04, 0.12}) {
                Game g(3, {.way = {.latency = latency}, .hub = hub, .loose = 0, .keyed = 0, .enemies = 1});
                World& she = g.world(has);
                const Soul gun = g.lying(has, kGun), magazine = g.lying(has, kMagazine), sight = g.lying(has, kSight);
                REQUIRE(g.grab(has, gun, 1));
                for (Soul part : {magazine, sight}) {
                    REQUIRE(g.grab(has, part));
                    REQUIRE(g.until(2, [&] { return she.join(0, g.thing(has, gun)); }));
                    she.release(0);
                }
                REQUIRE(she.store(1, 0) && she.lock(0));
                g.order("it is locked");
                int built = 0;
                const auto builds = [&] { return g.world(0).builds + g.world(1).builds + g.world(2).builds; };
                const auto look = [&](const char* when) {
                    const std::string how = testing::format("%s, locked by %d, %.0f ms, %s", hub ? "hub" : "level", has, latency * 1000, when);
                    for (int m = 0; m < 3; m++) {
                        CHECK_MSG(int(g.at(m).registry->find(g.id(gun))->owner) == has, "%s: for %d it belongs to %d", how.c_str(), m, g.at(m).registry->find(g.id(gun))->owner);
                        if (m != has) nobody_gets(g, m, gun, how), only_a_picture(g, m, gun, how);
                    }
                };
                const auto for_a_while = [&](double seconds, const char* when) {
                    for (const double end = g.now + seconds; g.now < end;) g.one(), look(when);
                };
                built = builds();
                look("in the holster");
                REQUIRE(she.draw(0, 0));
                for_a_while(0.6, "in her hand");
                g.order("she has it in her hand");
                REQUIRE(g.grab(has, gun, 1));
                for_a_while(0.3, "in both hands");
                for (int h = 0; h < 2; h++) she.release(h, true);
                for_a_while(1.6, "on its way home");
                CHECK(home(g, gun, has));
                g.order("home");
                look("home");
                REQUIRE(she.draw(1, 0));
                she.find_soul(gun)->in_a_terminal = true;
                she.release(1);
                for_a_while(1.5, "in a terminal");
                g.order("it lies in the terminal");
                look("in a terminal");
                REQUIRE(g.grab(has, gun));
                she.find_soul(gun)->in_a_terminal = false;
                for_a_while(0.3, "out of the terminal");
                she.release(0);
                for_a_while(1.6, "on its way home out of the terminal");
                CHECK(home(g, gun, has));
                CHECK_EQ(builds(), built);
            }
}

TEST(Locked_BothAtOnce) {
    // She presses the button at her holster in the moment in which he grips what is in it, and perhaps he puts it into his own at once, and locks it there. Either he has it, and her holster is empty and
    // locked to nothing; or it is locked, and his hand is open again after a trip to the host and back. As soon as the host has heard of the lock he gives it to nobody.
    for (const double loss : {0.0, 0.2})
        for (const auto [has, other] : kWho)
            for (const bool puts_it_away : {false, true}) {
                int locked = 0, taken = 0;
                for (int apart = -12; apart <= 12; apart++) {
                    constexpr double kLatency = 0.04;
                    Game g(3, {.seed = u64(apart + 13), .way = {.latency = kLatency}, .loose = 0, .keyed = 0, .enemies = 0});
                    g.may_be_invisible = 1.7;
                    World &she = g.world(has), &he = g.world(other);
                    const Soul gun = g.lying(has, kGun);
                    REQUIRE(g.grab(has, gun) && she.store(0, 0));
                    g.order("it is in her holster");
                    for (int p : {1, 2}) g.net.way[p].loss = loss;
                    const std::string how = testing::format("%d and %d, %d frames, %s, loss %.1f", has, other, apart, puts_it_away ? "put away" : "held", loss);
                    bool heard = false, away = false;
                    double gripped = 0, opened = 0;
                    const auto one = [&] {
                        g.one();
                        if (puts_it_away && !away && he.holds(0)) away = he.store(0, 2) && he.lock(2);
                        const Place p = g.place(gun);
                        heard |= int(p.tied.who) == has && g.owner(gun) == has;
                        CHECK_MSG(!heard || g.owner(gun) == has, "%s: the host has heard of the lock, and gives it away", how.c_str());
                        if (gripped > 0 && opened == 0 && !he.holds(0) && !he.handle(0) && !he.in_slot(2)) opened = g.now;
                    };
                    const auto reaches = [&] { gripped = g.reach(other, gun) ? g.now : 0; };
                    if (apart <= 0) she.lock(0);
                    else reaches();
                    for (int i = 0; i < std::abs(apart); i++) one();
                    if (apart <= 0) reaches();
                    else she.lock(0);
                    for (int i = 0; i < 72; i++) one();
                    g.order(how.c_str());
                    if (int(g.owner(gun)) == has) {
                        locked++;
                        CHECK_MSG(home(g, gun, has) && !he.holds(0) && !he.in_slot(2), "%s: it is hers, and not locked, or he has something: %s", how.c_str(), g.look_at(has, gun).c_str());
                        if (loss == 0 && gripped > 0) CHECK_MSG(opened > 0 && opened - gripped <= 2 * kLatency + 4 * g.rules.frame, "%s: his hand opens after %.3f s", how.c_str(), opened - gripped);
                    } else {
                        taken++;
                        CHECK_MSG(int(g.owner(gun)) == other && !she.in_slot(0) && !she.find_soul(gun, true) && int(g.place(gun).tied.who) != has, "%s: %s", how.c_str(), g.look_at(has, gun).c_str());
                        CHECK_MSG(puts_it_away ? home(g, gun, other, 2) : g.holds(other, gun) && !g.place(gun).tied, "%s: %s", how.c_str(), g.look_at(other, gun).c_str());
                        for (int m = 0; m < 3; m++)
                            if (m != has) CHECK_MSG(g.world(m).pocket(PeerId(has), 0) == World::Pocket::Plain, "%s: her holster looks locked", how.c_str());
                    }
                }
                CHECK_MSG(locked > 3 && taken > 3, "%d and %d: %d times it was locked, %d times he has had it", has, other, locked, taken);
            }
}

TEST(Locked_HeWasAskedForIt) {
    // She has it in her hand, and somebody has gripped it there. Before his question comes she puts it into her holster, locks it and has it in her hand again.
    for (const auto [has, other] : kWho) {
        int given = 0, kept = 0;
        for (const bool draws : {true, false})
            for (int wait = 0; wait < 8; wait++) {
                Game g(3, {.seed = u64(wait + 1), .loose = 0, .keyed = 0, .enemies = 0});
                g.may_be_invisible = 1.7;
                World& she = g.world(has);
                const Soul gun = g.lying(has, kGun);
                REQUIRE(g.grab(has, gun));
                g.order("she has it");
                REQUIRE(g.reach(other, gun));
                for (int i = 0; i < wait; i++) g.one();
                const bool in_time = she.store(0, 0) && she.lock(0) && (!draws || she.draw(0, 0));
                g.order("both at once");
                (in_time ? kept : given)++;
                CHECK_MSG(int(g.owner(gun)) == (in_time ? has : other), "%d and %d, %d frames: it belongs to %d", has, other, wait, int(g.owner(gun)));
                CHECK_MSG(in_time ? int(g.place(gun).tied.who) == has && !g.world(other).handle(0) && (draws ? g.holds(has, gun) : home(g, gun, has)) : g.holds(other, gun), "%d and %d, %d frames: %s", has, other, wait,
                          g.look_at(has, gun).c_str());
            }
        CHECK_MSG(given > 0 && kept > 0, "%d and %d: %d times he has got it, %d times not", has, other, given, kept);
    }
}

TEST(Locked_AChipInASocket) {
    // There all of them need it, and only she can pull it out. What lies beside it they can have.
    for (const auto [has, other] : kWho) {
        Game g(3, {.loose = 0, .keyed = 0, .enemies = 1});
        World& she = g.world(has);
        const Soul chip = locked_thing(g, has, kJunk), beside = g.lying(has, kJunk);
        const auto plugs_it_in = [&] {
            REQUIRE(she.draw(0, 0));
            g.step(0.3);
            REQUIRE(she.plug_in(0));
            g.order("it is in a socket");
        };
        const auto everybody_sees_it = [&](const char* when) {
            CHECK(g.place(chip).kind == Place::Kind::Free && int(g.place(chip).tied.who) == has);
            for (int m = 0; m < 3; m++) {
                if (m == has) continue;
                CHECK_MSG(g.at(m).core->stand_of(g.id(chip)).as == Standing::As::OnRails, "%s: %d has nothing that he could put into his socket: %s", when, m, g.look_at(m, chip).c_str());
                nobody_gets(g, m, chip, when);
                CHECK(g.world(m).pocket(PeerId(has), 0) == World::Pocket::LockedAndEmpty);
            }
        };
        plugs_it_in();
        everybody_sees_it("in the socket");
        REQUIRE(g.grab(other, beside));
        g.order("he has what lies beside it");
        g.world(other).release(0);
        // She pulls it out, and as soon as she lets go of it it is at her belt.
        REQUIRE(g.grab(has, chip));
        for (int i = 0; i < 40; i++) {
            g.one();
            for (int m = 0; m < 3; m++)
                if (m != has) nobody_gets(g, m, chip, "in her hand again");
        }
        g.order("she has pulled it out");
        for (int m = 0; m < 3; m++)
            if (m != has) only_a_picture(g, m, chip, "in her hand again");
        she.release(0);
        REQUIRE(g.until(1.5, [&] { return home(g, chip, has); }));
        g.order("home");
        // Without the lock it is there for everybody, in the next moment.
        plugs_it_in();
        everybody_sees_it("in the socket again");
        she.find_soul(chip)->tied = -1;
        g.step(0.1);
        REQUIRE_MSG(g.grab(other, chip), "%s", g.look_at(other, chip).c_str());
        g.order("she has opened the lock, and he has pulled it out");
        CHECK(g.holds(other, chip));
    }
}

TEST(Locked_ABlueHolsterGivesCopies) {
    // Below the blue it can be locked, too. Whoever grips it gets a copy, and what is locked stays where it is.
    for (const auto [has, other] : kWho) {
        Game g(3);
        const Soul gun = locked_thing(g, has, kGun);
        g.world(has).copies[0] = true;
        g.order("it gives copies");
        REQUIRE(g.reach(other, gun));
        REQUIRE(g.until(2, [&] { return g.world(other).holds(0); }));
        CHECK(!g.holds(other, gun));
        g.order("he has a copy");
        CHECK(home(g, gun, has));
        // And not any more as soon as it gives none.
        g.world(other).release(0);
        g.world(has).copies[0] = false;
        g.order("it gives no copies any more");
        nobody_gets(g, other, gun, "not blue any more");
    }
}

TEST(Locked_SomebodyComesLater) {
    // Or he was away for a moment. From his first frame on he sees it, and his hand finds nothing.
    enum class Where { Holster, Hand, Terminal, Socket };
    for (const Where where : {Where::Holster, Where::Hand, Where::Terminal, Where::Socket})
        for (const bool was_there : {false, true})
            for (const int has : {0, 1}) {
                Game g(was_there ? 3 : 2);
                g.may_be_invisible = 1.7;
                World& she = g.world(has);
                const Soul chip = locked_thing(g, has, kJunk);
                if (where != Where::Holster) REQUIRE(she.draw(0, 0));
                if (where == Where::Terminal) she.find_soul(chip)->in_a_terminal = true, she.release(0);
                if (where == Where::Socket) REQUIRE(she.plug_in(0));
                g.order("she has it");
                if (was_there) {
                    g.at(2).vanish();
                    g.step(0.5);
                    g.at(2).come_back();
                } else {
                    g.join(2);
                }
                int seen = 0;
                REQUIRE(g.until(12, [&] {
                    if (g.at(2).playing() && g.at(2).registry->find(g.id(chip))) nobody_gets(g, 2, chip, "he has just come"), seen++;
                    return g.everybody_in() && seen > 72;
                }));
                g.world(2).release(0);
                g.order("he is there");
                nobody_gets(g, 2, chip, "he is there");
                CHECK(g.world(2).pocket(PeerId(has), 0) == (where == Where::Holster ? World::Pocket::LockedAndFull : World::Pocket::LockedAndEmpty));
                CHECK_EQ(g.at(2).core->stand_of(g.id(chip)).as == Standing::As::OnRails, where == Where::Socket);
            }
}

TEST(Locked_HisHolsterLooksLocked) {
    // To everybody else, full or empty, from the button to the button.
    using Pocket = World::Pocket;
    for (const int has : {0, 1}) {
        Game g(3);
        World& she = g.world(has);
        const Soul s = locked_thing(g, has, kGun);
        const auto all_see = [&](Pocket p) {
            for (int m = 0; m < 3; m++) CHECK_MSG(g.world(m).pocket(PeerId(has), 0) == (m == has ? Pocket::Plain : p), "%d sees the holster of %d as %d", m, has, int(g.world(m).pocket(PeerId(has), 0)));
        };
        all_see(Pocket::LockedAndFull);
        REQUIRE(she.draw(0, 0));
        for (int i = 0; i < 60; i++) {
            g.one();
            for (int m = 0; m < 3; m++) CHECK_MSG(m == has || g.world(m).pocket(PeerId(has), 0) != Pocket::Plain, "%d frames after she has drawn it the holster looks open to %d", i, m);
        }
        all_see(Pocket::LockedAndEmpty);
        she.release(0);
        REQUIRE(g.until(1.5, [&] { return home(g, s, has); }));
        g.order("home");
        all_see(Pocket::LockedAndFull);
        REQUIRE(she.lock(0));
        g.order("she has opened it");
        all_see(Pocket::Plain);
        REQUIRE(she.lock(0) && she.draw(0, 0));
        g.order("locked again, and in her hand");
        all_see(Pocket::LockedAndEmpty);
        REQUIRE(she.other_belt(0));
        g.order("she has another belt");
        all_see(Pocket::Plain);
    }
}

TEST(Locked_ItFliesHome) {
    // Everybody sees it on its way from where it was into the holster, however far that is, and not later than in the game: there it takes a fifth of a second.
    for (const int who : {0, 2}) {
        Game g(3, {.way = {.latency = 0.02}});
        const Soul s = locked_thing(g, 1, kGun);
        World& she = g.world(1);
        for (int m = 0; m < 3; m++) g.world(m).body = [](PeerId p) { return Pose{{0.8f * float(p), 0, 0}, {}}; };
        REQUIRE(she.draw(0, 0));
        g.step(0.5);
        Object& gun = *she.find_soul(s);
        gun.in_a_terminal = true;
        she.release(0);
        gun.pose.p = {0, 1, 9};
        gun.velocity = {};
        g.step(1);
        const EntityId e = g.id(s);
        Pose was, is;
        REQUIRE(g.at(who).core->pose_of(e, was));
        const Vec3 from = was.p;
        CHECK(distance(from, {0, 1, 9}) < 0.1f);
        gun.in_a_terminal = false;
        gun.back_at = 0;
        int frames = 0;
        float farthest_step = 0;
        REQUIRE(g.until(2, [&] {
            g.at(who).core->pose_of(e, is);
            const float step = distance(is.p, was.p);
            farthest_step = std::max(farthest_step, step);
            was = is;
            frames += distance(is.p, from) > 0.6f && distance(is.p, {0.8f, 1, 0}) > 0.6f;
            return distance(is.p, {0.8f, 1, 0}) < 0.4f;
        }));
        CHECK_MSG(frames >= 6 && frames <= 15 && farthest_step < 3, "seen by %d: %d frames on its way, %.1f m in one of them", who, frames, farthest_step);
        g.step(1);
        CHECK(home(g, s, 1));
    }
}

TEST(Locked_InATerminalWhileHeIsBornAgain) {
    // She has laid her gun into it and dies. Whoever hangs in a tube shows the others his hands late, and what is in them with them. This is in none of them, and stays to be seen where it lies.
    Game g(3);
    const Soul s = locked_thing(g, 1, kGun);
    REQUIRE(g.world(1).draw(0, 0));
    g.step(0.3);
    g.world(1).find_soul(s)->in_a_terminal = true;
    g.world(1).release(0);
    g.step(3);
    REQUIRE(int(g.owner(s)) == 1 && g.place(s).kind == Place::Kind::Hand && g.place(s).hands == 0);
    for (int i : {0, 2}) g.world(i).away_ = {1}, g.world(i).born_[1] = std::nullopt;
    g.one();
    g.one();
    for (int i : {0, 2}) CHECK_MSG(g.world(i).pictures(s) == 1, "player %d sees %d", i, g.world(i).pictures(s));
    for (int i : {0, 2}) g.world(i).away_.clear(), g.world(i).born_.clear();
    g.order("he stands");
}

TEST(Locked_APouchHangsOpenInTheAir) {
    // Ben has hung up his own, which he has locked to his belt. The others see it hang there and cannot reach into it. Without the lock it is there for all.
    Game g(3, {.loose = 0, .keyed = 0, .enemies = 0});
    for (int m = 0; m < 3; m++) g.world(m).pouches = true;
    const Soul pouch = g.lying(2, kBag), knife = g.lying(2, kJunk), round = g.lying(2, kRound);
    World &ben = g.world(2), &anna = g.world(1);
    REQUIRE(g.grab(2, pouch, 0));
    for (Soul one : {knife, round}) {
        REQUIRE(g.grab(2, one, 1));
        g.step(0.3);
        REQUIRE(ben.put_in_bag(1, g.thing(2, pouch)));
        g.step(0.3);
    }
    REQUIRE(ben.store(0, 0) && ben.lock(0));
    g.order("it is locked to his belt");
    REQUIRE(ben.draw(0, 0) && ben.hang_up(0));
    ben.release(0);
    g.order("he has hung it up");
    CHECK(int(g.owner(pouch)) == 2 && g.place(pouch).kind == Place::Kind::Hand && g.place(pouch).hands == 0);
    for (int m : {0, 1}) {
        nobody_gets(g, m, pouch, "it hangs in the air");
        const Object* here = g.world(m).find_soul(pouch);
        REQUIRE(here && here->stand == Object::Stand::Rails);
        CHECK(here->open && here->shows_lock && here->stored.size() == 2 && here->in_hand && !here->reachable);
        CHECK(!g.world(m).take_from_bag(0, here->id) && !g.world(m).in_hand(0).size());
    }
    // He himself has it as always.
    REQUIRE(ben.take_from_bag(0, g.thing(2, pouch)));
    g.order("he has taken something out of it");
    ben.release(0);
    REQUIRE(g.grab(2, pouch) && ben.hang_up(0));
    ben.release(0);
    REQUIRE(g.until(2, [&] { return home(g, pouch, 2); }));
    REQUIRE(ben.lock(0) && ben.draw(0, 0) && ben.hang_up(0));
    ben.release(0);
    g.order("he has opened the lock and hung it up again");
    CHECK(g.place(pouch).kind == Place::Kind::Free);
    REQUIRE(anna.take_from_bag(0, g.thing(1, pouch)));
    g.order("and anna reaches into it");
    CHECK(int(g.owner(pouch)) == 2);
}

TEST(Clear_WhatSomebodyHasLockedAndLeftOutside) {
    // He has locked a pouch to his belt, has opened it and hung it up in the air, and a gun of his that is locked lies in a terminal. He neither holds nor wears them, so the button for
    // everything takes them along with what is in them, whoever wears and whoever presses, and so does a saved scene. For the others they are a picture in his hand.
    // Without the lock it is the same. What he has in his hand or in his holster stays, and nobody clears away what another player has.
    enum class By { Host, Anna, Ben, Scene };
    for (const int wears : {0, 1})
        for (const By by : {By::Host, By::Anna, By::Ben, By::Scene})
            for (const bool locks : {true, false}) {
                Game g(3, {.loose = 0, .keyed = 0, .enemies = 0});
                for (int m = 0; m < 3; m++) g.world(m).pouches = true;
                World& he = g.world(wears);
                const Soul pouch = g.lying(wears, kBag), knife = g.lying(wears, kJunk), gun = g.lying(wears, kGun), held = g.lying(wears, kMagazine), hers = g.lying(2, kMagazine);
                if (!he.in_slot(1)) REQUIRE(g.grab(wears, g.lying(wears, kGun), 1) && he.store(1, 1));  // a guest has brought one
                const Soul stays = he.find(he.in_slot(1))->soul;
                REQUIRE(he.lock(1));
                REQUIRE(g.grab(wears, pouch, 0) && g.grab(wears, knife, 1));
                g.step(0.3);
                REQUIRE(he.put_in_bag(1, g.thing(wears, pouch)));
                g.step(0.3);
                REQUIRE(he.store(0, 0));
                if (locks) REQUIRE(he.lock(0));
                g.order("the pouch is on his belt");
                REQUIRE(he.draw(0, 0) && he.hang_up(0));
                he.release(0);
                REQUIRE(g.grab(wears, gun, 1) && he.store(1, 2));
                if (locks) REQUIRE(he.lock(2));
                REQUIRE(he.draw(1, 2));
                he.find_soul(gun)->in_a_terminal = true;
                he.release(1);
                REQUIRE(g.grab(wears, held, 1) && g.grab(2, hers));
                g.order("the pouch hangs in the air, and the gun lies in the terminal");
                const std::string how = testing::format("worn by %d, %s, pressed by %d", wears, locks ? "locked" : "not locked", int(by));
                CHECK_MSG(g.entity(pouch) && g.entity(gun) && bool(g.place(pouch).tied) == locks && bool(g.place(gun).tied) == locks, "%s", how.c_str());
                if (by == By::Scene) g.world(0).clear(Clear::Everything), g.host().core->cleared();
                else g.at(int(by)).core->clear(Clear::Everything);
                g.order("the button was pressed");
                for (const Soul s : {pouch, knife, gun}) {
                    CHECK_MSG(!g.entity(s), "%s: #%u (%s) is still there", how.c_str(), s, g.ledger.story[s].c_str());
                    for (int m = 0; m < 3; m++) CHECK_MSG(!g.world(m).find_soul(s), "%s: %d still has #%u", how.c_str(), m, s);
                }
                CHECK_MSG(home(g, stays, wears, 1) && he.holds(1) && g.holds(2, hers), "%s: something is gone that somebody holds or wears", how.c_str());
            }
}

TEST(Clear_EachButtonTakesWhatItIsFor) {
    // What a guest has locked and left outside goes with the button that would take it if she were alone, and with no other. What stands there for her alone the host's button leaves to her.
    for (const Clear button : {Clear::EmptyMagazines, Clear::AllMagazines, Clear::Weapons, Clear::Everything})
        for (const u16 def : {kGun, kJunk}) {
            Game g(2, {.loose = 0, .keyed = 0, .enemies = 0});
            const Soul s = locked_thing(g, 1, def);
            REQUIRE(g.world(1).draw(0, 0));
            g.world(1).find_soul(s)->in_a_terminal = true;
            g.world(1).release(0);
            const Thing hers = g.world(1).make(def, {0, 1, 0}, Origin::Private, 0, g.ledger.create("of a lesson")).id;
            g.order("it lies in the terminal");
            const bool goes = button == Clear::Everything || (button == Clear::Weapons && def == kGun);
            g.host().core->clear(button);
            g.order("the button was pressed");
            CHECK_MSG((g.entity(s) == 0) == goes, "button %d, thing %d: it %s", int(button), int(def), g.entity(s) ? "is still there" : "is gone");
            CHECK_MSG(g.world(1).find(hers), "button %d: what is only for her is gone", int(button));
        }
}

TEST(Locked_ACardInASlot) {
    // A slot switches the card off that a hand pushes into it, and for so long it is in no hand. It is hers all the same, and comes out of the slot as it was.
    Game g(3);
    const Soul s = locked_thing(g, 1, kJunk);
    REQUIRE(g.world(1).draw(0, 0));
    g.order("she has it in her hand");
    const Thing card = g.world(1).into_a_slot(0);
    REQUIRE(card);
    for (int i = 0; i < 200; i++) {
        g.one();
        for (int m : {0, 2}) nobody_gets(g, m, s, "in a slot"), only_a_picture(g, m, s, "in a slot");
    }
    CHECK(int(g.place(s).tied.who) == 1);
    g.world(1).out_of_the_slot(0, card);
    g.order("she has it in her hand again");
    g.world(1).release(0);
    CHECK(g.until(1.5, [&] { return home(g, s, 1); }));
    g.order("it is in her holster");
}

TEST(Locked_IntoHisBagBeforeHeKnows) {
    // She locks it to her holster, he takes it out of there and puts it into his bag, all before he can have heard that it is locked. One of the two has it, also when
    // the host goes on in that moment.
    int in_his_bag = 0;
    for (const bool goes_on : {false, true})
        for (const auto [has, takes] : {std::pair{0, 1}, std::pair{1, 0}, std::pair{1, 2}})
            for (int wait = 0; wait < 12; wait++) {
                Game g(3, {.seed = u64(wait + 1), .loose = 0, .keyed = 0, .enemies = 0});
                g.may_be_invisible = 1.7;
                World &she = g.world(has), &he = g.world(takes);
                const Soul gun = g.lying(has, kGun), bag = g.lying(takes, kBag);
                REQUIRE(g.grab(takes, bag) && he.wear(0));
                REQUIRE(g.grab(has, gun) && she.store(0, 0));
                g.order("it is in her holster");
                REQUIRE(she.lock(0));
                for (int i = 0; i < wait % 4; i++) g.one();
                if (!g.reach(takes, gun)) continue;  // he has heard of it by now
                bool in_it = false;
                for (int i = 0; i < 24 && !in_it; i++) g.one(), in_it = he.holds(0) && he.put_in_bag(0, g.thing(takes, bag));
                for (int i = 0; i < wait; i++) g.one();
                if (!goes_on) g.order("it is settled");
                const std::vector<int> all = in_the_next_scene(g, gun);
                CHECK_MSG(sum(all) == 1 && all[size_t(has)] + all[size_t(takes)] == 1, "locked by %d, taken by %d, %d frames, %s: they have%s", has, takes, wait, in_it ? "in his bag" : "in his hand", told(all).c_str());
                in_his_bag += in_it;
            }
    CHECK_MSG(in_his_bag > 10, "he has put it into his bag %d times", in_his_bag);
}

TEST(Locked_IntoABagThatGoesBackToAFriend) {
    // The same with a bag that is his only until all is told: in the hub one that lies there, into which he has just put something, in a level one that a friend has hung
    // up in the air. It does not go back before it is certain whose the gun is, for it would take the gun along, and that is still an item.
    struct Who { int has, takes, whose; };
    for (const bool hub : {true, false})
        for (const auto [has, takes, whose] : {Who{2, 1, 0}, Who{0, 1, 2}, Who{2, 1, 2}, Who{0, 1, 0}}) {
            int in_it = 0;
            for (int wait = 14; wait < 38; wait += 4) {
                Game g(3, {.seed = u64(wait), .hub = hub, .loose = 0, .keyed = 0, .enemies = 0});
                g.may_be_invisible = 1.7;
                World &she = g.world(has), &he = g.world(takes);
                const Soul gun = g.lying(has, kGun), bag = g.lying(whose, kBag), round = g.lying(takes, kRound);
                REQUIRE(g.grab(has, gun) && she.store(0, 0));
                if (!hub) {
                    REQUIRE(g.grab(whose, bag));
                    g.step(0.5);
                    REQUIRE(g.world(whose).hang_up(0));
                    g.world(whose).release(0);
                }
                REQUIRE(g.grab(takes, round, 1));
                g.order("the gun is in her holster, and he has a round in his hand");
                REQUIRE(he.put_in_bag(1, g.thing(takes, bag)));
                for (int i = 0; i < wait; i++) g.one();
                REQUIRE(she.lock(0));
                g.one();
                REQUIRE(g.reach(takes, gun));
                g.one();
                g.net.way[takes].latency = 0.2;  // the host hears that he has asked for it, and only later that he has it
                REQUIRE(g.until(0.1, [&] { return he.holds(0); }));
                g.one();
                in_it += he.put_in_bag(0, g.thing(takes, bag));
                g.order("it is settled");
                std::map<Soul, int> all;
                for (int m = 0; m < 3; m++) g.world(m).souls(all);
                CHECK_MSG(all[gun] == 1, "%s, locked by %d, taken by %d, bag of %d, %d frames: it is there %d times", hub ? "hub" : "level", has, takes, whose, wait, all[gun]);
            }
            CHECK_MSG(in_it == 6, "%s: he has put it into the bag %d times", hub ? "hub" : "level", in_it);
        }
}

TEST(Locked_ItBecomesAPartOfHerGun) {
    // As in the game: what is joined to something larger is locked to nothing any more, and all of it is an ordinary thing.
    for (const auto [has, other] : kWho) {
        Game g(3);
        World& she = g.world(has);
        const Soul sight = locked_thing(g, has, kSight), gun = g.lying(has, kGun);
        REQUIRE(she.draw(0, 0));
        REQUIRE(g.until(3, [&] { return she.join(0, g.thing(has, gun)); }));
        she.release(0);
        g.order("it is on her gun");
        CHECK(g.place(sight).kind == Place::Kind::Part && !g.place(gun).tied);
        for (int m = 0; m < 3; m++) CHECK(g.world(m).pocket(PeerId(has), 0) == World::Pocket::Plain);
        REQUIRE(g.grab(other, gun));
        g.order("he has all of it");
        CHECK(g.holds(other, gun) && int(g.owner(sight)) == other);
    }
}

TEST(Locked_UntilSheOpensIt) {
    // In the next moment everybody can have it: he reaches for it in every frame.
    for (const auto [has, other] : kWho)
        for (const double latency : {0.002, 0.1}) {
            Game g(3, {.way = {.latency = latency}});
            const Soul s = locked_thing(g, has, kGun);
            for (int i = 0; i < 30; i++) {
                g.one();
                CHECK(!g.reach(other, s));
            }
            REQUIRE(g.world(has).lock(0));
            const double opened = g.now;
            REQUIRE(g.until(1, [&] { return g.reach(other, s); }));
            CHECK_MSG(g.now - opened <= 2 * latency + 4 * g.rules.frame, "after %.3f s", g.now - opened);
            g.order("he has it");
            CHECK(g.holds(other, s) && !g.place(s).tied);
            CHECK(g.world(other).store(0, 0));
            g.order("and keeps it");
        }
}

TEST(Locked_UntilTheHolsterIsGone) {
    // She takes off what it belongs to, and has it in her hand, or it is on its way.
    for (const auto [has, other] : kWho)
        for (const bool in_hand : {true, false}) {
            Game g(3);
            World& she = g.world(has);
            const Soul s = locked_thing(g, has, kGun);
            REQUIRE(she.draw(0, 0));
            g.order("she has it in her hand");
            if (!in_hand) {
                she.release(0);
                g.one();
                if (she.in_slot(0)) continue;  // it was faster
            }
            REQUIRE(she.other_belt(0));
            if (in_hand) {
                g.step(0.2);
                CHECK(!g.place(s).tied);
                REQUIRE(g.reach(other, s));
            } else {
                g.order("it lies there");
                CHECK(g.place(s).kind == Place::Kind::Free && !g.place(s).tied);
                REQUIRE(g.grab(other, s));
            }
            g.order("he has it");
            CHECK(g.holds(other, s));
            // The new one of hers takes what she likes.
            const Soul one_more = g.lying(has, kGun);
            REQUIRE(g.grab(has, one_more));
            CHECK(she.store(0, 0));
        }
}

TEST(Locked_UsedUp) {
    for (const int has : {0, 1}) {
        Game g(3);
        World& she = g.world(has);
        const Soul s = locked_thing(g, has, kJunk);
        REQUIRE(she.draw(0, 0));
        g.order("she has it in her hand");
        she.use_up(g.thing(has, s), "crushed");
        g.order("and it is no more");
        for (int m = 0; m < 3; m++) CHECK(g.world(m).pocket(PeerId(has), 0) == World::Pocket::Plain && g.world(m).pictures(s) == 0);
        const Soul other = g.lying(has, kGun);
        REQUIRE(g.grab(has, other));
        CHECK(she.store(0, 0));
    }
}

TEST(Locked_SheGoes) {
    // Out of the hub she has it with her, and nobody else has. In a level it is the others' from then on, wherever it was, and they can take it; when she has gone with a word she does not have it, and nothing
    // brings it to her belt when she is alone. Without a word she has hers as well: rather twice than not at all.
    enum class Where { Holster, Hand, OnItsWay, Socket, InTheAir };
    for (const bool hub : {false, true})
        for (const bool with_a_word : {true, false})
            for (const Where where : {Where::Holster, Where::Hand, Where::OnItsWay, Where::Socket, Where::InTheAir}) {
                Game g(3, {.hub = hub, .loose = 0, .keyed = 0, .enemies = 0});
                g.may_be_invisible = 1.7;
                for (int m = 0; m < 3; m++) g.world(m).pouches = true;
                World& she = g.world(1);
                const Soul s = locked_thing(g, 1, where == Where::InTheAir ? kBag : kJunk);
                if (where != Where::Holster) {
                    REQUIRE(she.draw(0, 0));
                    g.step(0.5);
                }
                if (where == Where::Socket) REQUIRE(she.plug_in(0));
                if (where == Where::InTheAir) REQUIRE(she.hang_up(0));
                if (where == Where::OnItsWay || where == Where::InTheAir) she.release(0);
                if (where != Where::OnItsWay) g.order("she has it");
                const std::string how = testing::format("%s, %s, %d", hub ? "in the hub" : "in a level", with_a_word ? "with a word" : "without", int(where));
                Machine& m = g.at(1);
                if (with_a_word) {
                    REQUIRE(g.until(4, [&] { return m.say_goodbye(); }));
                    m.leave();
                } else {
                    m.vanish();
                }
                // She goes on without the mod.
                for (int i = 1; i < 200; i++) she.step(g.now + i * g.rules.frame, g.rules.frame), she.frame_is_over();
                const Object* hers = she.find_soul(s, true);
                const bool has_it = hers && (hers->slot >= 0 || hers->tied >= 0);
                CHECK_MSG(has_it == (hub || !with_a_word), "%s: she has %s", how.c_str(), hers ? she.describe(hers->id).c_str() : "nothing");
                std::map<Soul, int> with_her;
                she.souls(with_her);
                for (auto& [one, n] : with_her) hub ? g.ledger.set(one, Ledger::Fate::Open, "went with her") : void(g.ledger.torn.insert(one));
                g.order(how.c_str());
                if (hub && with_a_word) {
                    CHECK_MSG(g.entity(s) == 0 && g.world(0).pictures(s) + g.world(2).pictures(s) == 0, "%s: somebody has it still", how.c_str());
                    continue;
                }
                if (hub && !g.entity(s)) continue;  // her last words have come through
                CHECK_MSG(int(g.owner(s)) == 0 && g.place(s).kind == Place::Kind::Free && !g.place(s).tied, "%s: %s", how.c_str(), g.look_at(0, s).c_str());
                REQUIRE_MSG(g.grab(2, s), "%s: his hand does not find it: %s", how.c_str(), g.look_at(2, s).c_str());
                g.order("he has it");
                CHECK_MSG(g.holds(2, s) && g.world(2).store(0, 0), "%s: he cannot put it away", how.c_str());
            }
}

TEST(Locked_SomebodyDies) {
    // Her hands open, and what she has locked goes home. As long as she is dead nothing is to be seen of it, and nobody gets it. When she stands again she has it.
    for (const int has : {0, 1}) {
        Game g(3);
        World& she = g.world(has);
        const Soul s = locked_thing(g, has, kGun);
        REQUIRE(she.draw(0, 0));
        g.order("she has it in her hand");
        g.may_be_invisible = 1e9;
        g.at(has).core->drop_everything();
        for (int m = 0; m < 3; m++)
            if (m != has) g.world(m).no_body = {PeerId(has)};
        REQUIRE(g.until(1.5, [&] { return home(g, s, has); }));
        for (int i = 0; i < 200; i++) {
            g.one();
            for (int m = 0; m < 3; m++)
                if (m != has) nobody_gets(g, m, s, "she is dead");
        }
        for (int m = 0; m < 3; m++) {
            if (m == has) continue;
            CHECK_EQ(g.world(m).seen()[s].all(), 0);
            g.world(m).no_body.clear();
        }
        g.order("she stands again");
        CHECK(home(g, s, has));
    }
}

TEST(Locked_TheHostGoesOn) {
    // It goes along with her, locked as before: out of the holster and off its way there. Out of her hand it is not locked any more, as alone. What lies in a terminal or sits in a socket when a level is over is
    // lost, as alone; in the hub it is in her stash.
    enum class Where { Holster, Hand, OnItsWay, Terminal, Socket };
    for (const bool hub : {false, true})
        for (const int has : {0, 1})
            for (const Where where : {Where::Holster, Where::Hand, Where::OnItsWay, Where::Terminal, Where::Socket})
                for (int wait = 0; wait < (where == Where::OnItsWay ? 14 : 1); wait += 3) {
                    Game g(3, {.seed = u64(wait + 1), .hub = hub});
                    g.may_be_invisible = 1.7;
                    World& she = g.world(has);
                    const Soul s = locked_thing(g, has, kJunk);
                    if (where != Where::Holster) {
                        REQUIRE(she.draw(0, 0));
                        g.step(0.5);
                    }
                    if (where == Where::Terminal) she.find_soul(s)->in_a_terminal = true;
                    if (where == Where::Socket) REQUIRE(she.plug_in(0));
                    if (where == Where::Terminal || where == Where::OnItsWay) she.release(0);
                    if (where != Where::OnItsWay) g.step(1);
                    for (int i = 0; i < wait; i++) g.one();
                    const std::vector<int> all = in_the_next_scene(g, s);
                    const std::string how = testing::format("%s, locked by %d, %d, %d frames: they have%s", hub ? "hub" : "level", has, int(where), wait, told(all).c_str());
                    const bool lost = !hub && (where == Where::Terminal || where == Where::Socket);
                    CHECK_MSG(sum(all) == !lost && all[size_t(has)] == !lost, "%s", how.c_str());
                    if (where == Where::Holster || where == Where::OnItsWay) CHECK_MSG(home(g, s, has), "%s: %s", how.c_str(), g.look_at(has, s).c_str());
                    if (where == Where::Hand) CHECK_MSG(g.holds(has, s) && !g.place(s).tied, "%s: %s", how.c_str(), g.look_at(has, s).c_str());
                }
}

TEST(Locked_TheSessionEnds) {
    // The host ends it, or the connection is gone. What is locked is hers, wherever it was. The host keeps all that has been in his level: with him it is an ordinary thing.
    enum class Where { Holster, Hand, Socket };
    for (const bool hub : {false, true})
        for (const auto [has, other] : kWho)
            for (const bool with_a_word : {true, false})
                for (const Where where : {Where::Holster, Where::Hand, Where::Socket}) {
                    Game g(3, {.hub = hub});
                    World& she = g.world(has);
                    const Soul s = locked_thing(g, has, kJunk);
                    if (where != Where::Holster) REQUIRE(she.draw(0, 0));
                    g.step(0.3);
                    if (where == Where::Socket) REQUIRE(she.plug_in(0));
                    g.order("she has it");
                    if (with_a_word) {
                        g.host().core->session_ended(true);
                        g.host().registry->flush(g.now);
                        for (const double end = g.now + 0.2; g.now < end;) {
                            g.now = g.net.now = g.now + g.rules.frame;
                            for (int p : {1, 2}) g.at(p).begin(g.now, g.rules.frame), g.at(p).end(g.now);
                        }
                        g.host().registry.reset();
                    }
                    for (int p : {1, 2}) g.at(p).core->session_ended(true);
                    if (!with_a_word) g.host().core->session_ended(true);
                    const std::string how = testing::format("%s, locked by %d, %s, %d", hub ? "hub" : "level", has, with_a_word ? "with a word" : "without", int(where));
                    const Object* hers = she.find_soul(s, true);
                    CHECK_MSG(hers && hers->tied == 0 && (where == Where::Holster ? hers->slot == 0 : where == Where::Socket ? hers->plugged : g.holds(has, s)), "%s: she has %s", how.c_str(), hers ? she.describe(hers->id).c_str() : "nothing");
                    for (int m = 0; m < 3; m++) {
                        if (m == has) continue;
                        const Object* here = g.world(m).find_soul(s, true);
                        CHECK_MSG((here != nullptr) == (m == 0 && !hub) && (!here || (here->tied < 0 && !here->shut)), "%s: %d has %s", how.c_str(), m, here ? g.world(m).describe(here->id).c_str() : "nothing");
                    }
                    for (int m = 0; m < 3; m++)
                        for (const std::string& c : g.world(m).crimes) CHECK_MSG(false, "%s: %s", how.c_str(), c.c_str());
                }
}

TEST(Locked_TheFeatureIsSwitchedOff) {
    // At hers: the others keep the last picture of it, locked, and get nothing. At his: he sees nothing of it, and all is as before when it is on again.
    for (const auto [has, other] : kWho)
        for (const int off : {has, other}) {
            if (!off) continue;
            Game g(3);
            g.may_be_invisible = 1e9;
            const Soul s = locked_thing(g, has, kGun);
            g.at(off).switch_off();
            for (int i = 0; i < 72; i++) {
                g.one();
                if (off == has) nobody_gets(g, other, s, "it is off at hers");
            }
            g.at(off).switch_on();
            g.order("it is on again");
            CHECK(home(g, s, has));
            nobody_gets(g, other, s, "it is on again");
        }
    // At the host's: nobody is there who says once more where her things are when she is gone. By the registry they are not hers any more, so the lock counts no more either.
    Game g(3, {.loose = 0, .keyed = 0, .enemies = 0});
    g.may_be_invisible = 1e9;
    const Soul chip = locked_thing(g, 1, kJunk);
    REQUIRE(g.world(1).draw(0, 0));
    g.step(0.3);
    REQUIRE(g.world(1).plug_in(0));
    g.order("it is in a socket");
    g.host().switch_off();
    g.step(0.5);
    nobody_gets(g, 2, chip, "off at the host's");
    g.at(1).vanish();
    g.step(0.5);
    CHECK_MSG(g.grab(2, chip), "%s", g.look_at(2, chip).c_str());
    g.step(1);
    CHECK_MSG(g.holds(2, chip) && int(g.at(2).registry->find(g.at(2).entity(g.thing(2, chip)))->owner) == 2, "%s", g.look_at(2, chip).c_str());
    g.host().switch_on();
}

TEST(Locked_AnEnemySnatchesTheHostsOwn) {
    // As alone: a moment later it flies out of his hand into her holster, and nobody tells him. It is hers, for everybody, and nobody takes it out of his hand meanwhile.
    Game g(3, {.enemies = 1});
    const Soul s = locked_thing(g, 0, kGun);
    World& w = g.world(0);
    REQUIRE(w.draw(0, 0));
    g.step(0.5);
    Object& gun = *w.find_soul(s);
    gun.in_a_terminal = true;  // so it lies there for a moment
    w.release(0);
    g.step(0.2);
    REQUIRE(w.enemy_can_take(gun.id));
    w.enemy_takes(gun.id, g.enemies.front());
    REQUIRE(g.host().core->with_enemy(gun.id, g.enemies.front(), Place::Kind::EnemyHand, 1, {}));
    REQUIRE(g.until(1, [&] { return g.place(s).kind == Place::Kind::EnemyHand; }));
    g.step(0.2);
    for (int m : {1, 2}) nobody_gets(g, m, s, "an enemy has it");
    w.enemy_drops(gun.id);
    gun.in_a_terminal = false;
    REQUIRE_MSG(g.until(3, [&] { return w.in_slot(0) == gun.id; }), "%s", g.look_at(0, s).c_str());
    g.order("it is in her holster");
    CHECK_MSG(home(g, s, 0), "%s", g.look_at(1, s).c_str());
    // And in her hand when she draws it.
    REQUIRE(w.draw(0, 0));
    g.order("she has drawn it");
    CHECK(g.place(s).kind == Place::Kind::Hand && g.place(s).hands != 0);
}

// ---- the pictures of the other players

namespace {
/// They go through it on this machine.
bool walked_over(Game& g, int machine, Soul s) { return g.world(machine).find_soul(s)->passes; }
void nobody_stands_there(Game& g) {
    for (auto& m : g.machines)
        if (m) m->world->player_at = [](Vec3) { return false; };
}
}  // namespace

TEST(Passing_WhatLiesThereIsKickedByNobody) {
    // Whoever it belongs to, and also what lay there before anybody else had come.
    Game g(1, {.keyed = 2});
    std::vector<Soul> all = {g.lying(0, kGun), g.lying(0, kMagazine), g.lying(0, kBag)};
    for (Soul s : all) CHECK_MSG(!walked_over(g, 0, s), "alone nobody walks over #%u", s);
    CHECK_EQ(g.world(0).let_pass, 0);
    g.join(1);
    REQUIRE(g.until(10, [&] { return g.everybody_in(); }));
    for (auto& [key, s] : g.key_souls) all.push_back(s);
    for (Soul s : all) CHECK_MSG(walked_over(g, 0, s), "she kicks #%u as she comes", s);
    g.world(1).release(0);
    const Soul hers = g.lying(1, kGun);
    CHECK(walked_over(g, 1, hers));
    // Taken over by the one and by the other.
    REQUIRE(g.grab(1, all[0]));
    g.order("anna has it");
    g.world(1).release(0);
    g.order("anna has put it down");
    CHECK(walked_over(g, 1, all[0]));
    REQUIRE(g.grab(0, all[0]));
    g.step(0.5);
    CHECK(!walked_over(g, 0, all[0]));
    g.world(0).release(0);
    g.order("the host has put it down");
    CHECK(walked_over(g, 0, all[0]));
}

TEST(Passing_WhatHePutDownWhileHeWasAlone) {
    // He has it in his hand when she is lost, and puts it down when nobody is there. All that was hers becomes his in one frame. When she is back she walks over everything, however much it is.
    for (const double later : {0.0, 0.1, 0.2, 0.3, 0.4}) {
        Game g(2, {.loose = 0, .keyed = 0, .enemies = 0});
        const Soul gun = g.lying(0, kGun);
        std::vector<Soul> all;
        for (int i = 0; i < 6 * Tuning().let_pass_per_frame; i++) all.push_back(g.world(1).find(g.make(1, kJunk))->soul);
        REQUIRE(g.grab(0, gun));
        g.order("he has the gun in his hand");
        CHECK(!walked_over(g, 0, gun));
        g.at(1).vanish();
        REQUIRE(g.until(12, [&] { return g.host().registry->phase(1) == rep::PeerPhase::Absent && g.world(0).find_soul(all.back())->stand == Object::Stand::Live; }));
        g.world(0).release(0);
        g.step(3 + later);
        for (Soul s : all) CHECK(!walked_over(g, 0, s));
        all.push_back(gun);
        g.join(1);
        REQUIRE(g.until(10, [&] { return g.host().registry->phase(1) != rep::PeerPhase::Absent; }));
        // Everything is looked at twice a second, and a few of them are decided about in one frame.
        g.step(Tuning().look + 0.15);
        for (Soul s : all) CHECK_MSG(walked_over(g, 0, s), "%.1f s: she kicks #%u", later, s);
    }
}

TEST(Passing_WhatIsBornBesideHim) {
    // Out of a crate, a machine or a gun: he goes through it before the physics has looked at it once.
    Game g(2);
    const Thing t = g.make(0, kJunk);
    g.one();
    CHECK(g.world(0).find(t)->passes);
    g.order("it lies there");
}

TEST(Passing_ALevelFullOfThings) {
    Game g(2);
    g.step(1);
    std::vector<Thing> all;
    for (int i = 0; i < 60; i++) all.push_back(g.make(0, kJunk));
    int most = 0;
    for (int i = 0; i < 72; i++) {
        const int before = g.world(0).let_pass;
        g.one();
        most = std::max(most, g.world(0).let_pass - before);
    }
    CHECK_EQ(most, Tuning().let_pass_per_frame);
    for (Thing t : all) CHECK(g.world(0).find(t)->passes);
}

TEST(Passing_WhatIsInAHandStrikesHim) {
    for (int who = 0; who < 2; who++) {
        Game g(2);
        const Soul club = g.lying(who, kJunk);
        World& w = g.world(who);
        REQUIRE(walked_over(g, who, club) && g.grab(who, club));
        g.one();
        CHECK_MSG(!walked_over(g, who, club), "it goes through him in the frame in which it is gripped");
        g.step(1);
        CHECK(!walked_over(g, who, club));
        // Into a holster, out of it, and into the other hand.
        const Soul gun = g.lying(who, kGun);
        REQUIRE(g.grab(who, gun, 1));
        g.step(0.3);
        REQUIRE(w.store(1, 0));
        g.step(0.5);
        CHECK(!walked_over(g, who, gun));
        REQUIRE(w.draw(1, 0));
        g.step(0.3);
        CHECK(!walked_over(g, who, gun) && !walked_over(g, who, club));
    }
}

TEST(Passing_WhatIsThrownStrikesHimUntilItLies) {
    for (int who = 0; who < 2; who++) {
        Game g(2);
        nobody_stands_there(g);
        const Soul club = g.lying(who, kJunk);
        World& w = g.world(who);
        REQUIRE(g.grab(who, club));
        g.step(0.4);
        w.release(0, true);
        Object& o = *w.find_soul(club);
        o.velocity = {2, 0, 0};
        o.moves_until = g.now + 1.2;
        for (int frames = 0; g.now < o.moves_until - 0.02; frames++) {
            g.one();
            CHECK_MSG(!o.passes, "%d frames after it was thrown it goes through him", frames);
        }
        CHECK_MSG(g.until(0.5, [&] { return o.passes; }), "he kicks what was thrown at him");
        // The physics never lets a gun that lies there open come to rest quite.
        REQUIRE(g.grab(who, club));
        g.step(0.4);
        w.mischief.trembles = 0.0002f;
        w.release(0);
        CHECK_MSG(g.until(1.2, [&] { return o.passes; }), "he kicks what trembles");
        w.mischief.trembles = 0;
        g.order("it lies there");
    }
}

TEST(Passing_APartBeforeTheHostHasAnswered) {
    // She has taken his gun apart and let go of both, and hears nothing of the host yet.
    for (u64 seed = 1; seed < 5; seed++) {  // (either of them can stay in her hand)
        Game g(2, {.seed = seed});
        const Soul gun = g.lying(0, kGun), sight = g.lying(0, kSight);
        REQUIRE(g.grab(0, sight) && g.world(0).join(0, g.thing(0, gun)));
        g.world(0).release(0);
        g.order("the sight is on the gun");
        g.net.way[1].latency = 2;
        World& w = g.world(1);
        REQUIRE(w.grab(0, g.thing(1, gun)));
        g.step(0.3);
        REQUIRE(w.split(0));
        g.step(0.3);
        w.release(0);
        g.step(1.5);
        CHECK_MSG(walked_over(g, 1, gun) && walked_over(g, 1, sight), "she kicks the %s", walked_over(g, 1, gun) ? "sight" : "gun");
        g.net.way[1].latency = 0.02;
        g.order("the host has answered");
    }
}

TEST(Passing_LetGoOfInsideOfHim) {
    for (const bool throws : {false, true}) {
        Game g(2);
        const Soul club = g.lying(0, kJunk);
        REQUIRE(g.grab(0, club));
        g.step(0.4);
        g.world(0).player_at = [](Vec3) { return true; };
        g.step(0.2);
        CHECK(!walked_over(g, 0, club));  // it strikes him as long as somebody has it
        g.world(0).release(0, throws);
        g.one();
        CHECK_MSG(walked_over(g, 0, club), "it is shot out of him");
        g.step(0.3);
        CHECK(walked_over(g, 0, club));
    }
}

TEST(Passing_WhatIsLeftToSomebody) {
    // She vanishes, and what was hers is the host's: a friend of theirs stands in it before anything is decided about it. What she has thrown a moment before that flies on.
    Game g(3);
    nobody_stands_there(g);
    const Soul lies = g.lying(1, kGun), flies = g.lying(1, kJunk);
    REQUIRE(g.grab(1, flies));
    g.step(0.4);
    g.world(1).release(0, true);
    Object& thrown = *g.world(1).find_soul(flies);
    thrown.velocity = {2, 0, 0};
    thrown.moves_until = g.now + 9;
    g.step(0.4);
    g.at(1).vanish();
    REQUIRE(g.until(12, [&] { return g.world(0).find_soul(lies)->stand == Object::Stand::Live; }));
    CHECK_MSG(walked_over(g, 0, lies), "in this frame the physics still finds him in it");
    REQUIRE(g.world(0).find_soul(flies)->stand == Object::Stand::Live);
    CHECK_MSG(!walked_over(g, 0, flies), "it flies through everybody");
    g.order("she is gone");
    CHECK(walked_over(g, 0, flies));
}

TEST(Passing_WhatHeHadBeforeSomebodyElseIsLeftToHim) {
    // He has thrown it or handed it to her, she has put it down and goes. A friend of theirs stands in it when it is the host's again, and what he did with it once counts no more.
    for (const bool thrown : {false, true}) {
        Game g(3);
        nobody_stands_there(g);
        const Soul club = g.lying(0, kJunk);
        REQUIRE(g.grab(0, club));
        g.step(0.4);
        if (thrown) {
            g.world(0).release(0, true);
            Object& o = *g.world(0).find_soul(club);
            o.velocity = {2, 0, 0};
            o.moves_until = g.now + 3;
            g.step(0.15);
            REQUIRE(g.grab(1, club));
        } else {
            REQUIRE(g.world(1).grab_handle(0, g.entity(club)));
        }
        REQUIRE(g.until(2, [&] { return g.owner(club) == 1; }));
        g.step(0.5);
        g.world(1).release(0);
        g.order("anna has put it down");
        g.at(1).vanish();
        g.world(0).player_at = [](Vec3) { return true; };
        REQUIRE(g.until(12, [&] { return g.world(0).find_soul(club)->stand == Object::Stand::Live; }));
        CHECK_MSG(walked_over(g, 0, club), "%s: the physics shoots it out of who stands in it", thrown ? "thrown" : "handed over");
        g.order("she is gone");
    }
}

TEST(Passing_AllThatIsLeftAtOnce) {
    // She has laid out everything that she had, and he stands among it when it becomes the host's in one frame.
    Game g(3);
    nobody_stands_there(g);
    std::vector<Soul> all;
    for (int i = 0; i < 4 * Tuning().let_pass_per_frame; i++) all.push_back(g.world(1).find(g.make(1, kJunk))->soul);
    g.order("it lies there");
    g.at(1).vanish();
    const auto his = [&] { return std::count_if(all.begin(), all.end(), [&](Soul s) { return g.world(0).find_soul(s)->stand == Object::Stand::Live; }); };
    REQUIRE(g.until(12, [&] { return his() > 0; }));
    int kicked = 0;
    for (Soul s : all) kicked += g.world(0).find_soul(s)->stand == Object::Stand::Live && !walked_over(g, 0, s);
    CHECK_MSG(his() > Tuning().let_pass_per_frame && kicked == 0, "%d things are his by now, and %d of them are kicked", int(his()), kicked);
    g.order("she is gone");
}

TEST(Passing_WhatAnEnemyHas) {
    Game g(2, {.enemies = 1});
    nobody_stands_there(g);
    const Soul club = g.lying(0, kJunk);
    World& w = g.world(0);
    const Thing t = g.thing(0, club);
    REQUIRE(walked_over(g, 0, club) && w.enemy_can_take(t));
    w.enemy_takes(t, g.enemies.front());
    REQUIRE(g.host().core->with_enemy(t, g.enemies.front(), Place::Kind::EnemyHand, 1, {}));
    g.one();
    CHECK_MSG(!walked_over(g, 0, club), "his first blow goes through her");
    g.step(1);
    CHECK(!walked_over(g, 0, club));
    g.host().core->let_go(t);
    w.enemy_drops(t);
    Object& o = *w.find(t);
    o.velocity = {2, 0, 0};
    o.moves_until = g.now + 0.6;
    g.step(0.5);
    CHECK_MSG(!walked_over(g, 0, club), "what he has thrown goes through her");
    g.order("he has thrown it");
    CHECK(walked_over(g, 0, club));
}

TEST(Passing_WhatSticksInSomebody) {
    // It goes where he goes, and has arrived. Whoever brushes against it does not lead him about by it.
    Game g(2, {.enemies = 1});
    const Soul knife = g.lying(0, kJunk);
    REQUIRE(g.grab(0, knife));
    g.step(0.3);
    REQUIRE(g.world(0).stab(0, g.enemies.front()));
    g.step(0.3);
    CHECK(walked_over(g, 0, knife));
    g.order("it sticks in him");
}

TEST(Passing_AfterwardsEverythingIsAsTheGameHasMadeIt) {
    const auto as_before = [](Game& g, int machine) {
        for (auto& [t, o] : g.world(machine).objects()) CHECK_MSG(o->doomed || !o->passes, "nobody is there who could walk over %s", g.world(machine).describe(t).c_str());
    };
    for (const bool ends : {false, true}) {
        Game g(2);
        const Soul hers = g.lying(1, kGun), his = g.lying(0, kMagazine);
        REQUIRE(walked_over(g, 1, hers) && walked_over(g, 0, his));
        if (ends) {
            g.close_the_game();
            as_before(g, 0);
            g.step(2);
            as_before(g, 1);
            continue;
        }
        g.at(1).switch_off();
        as_before(g, 1);
        g.step(0.5);
        g.at(1).switch_on();
        g.order("it is on again");
        CHECK(walked_over(g, 0, his));
    }
}

}  // namespace coop::items
