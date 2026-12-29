// What a guest has and strikes an enemy with stands at the host as a body of the physics (docs/COMBAT.md, 14), and what sticks in an enemy goes on sticking in him,
// whoever has it. Who pulls at it is not asked here: the tests do what game/led does.
#include "game.hpp"

namespace coop::items {

namespace {

using Stand = Object::Stand;

struct Fight : Game {
    explicit Fight(int players = 2) : Game(players, {.enemies = 1, .blades = true}) {}
    explicit Fight(const Rules& r) : Game(2, r) {}
    EntityId guard() const { return enemies.front(); }
    Object* hosts(Soul s) { return world(0).find_soul(s); }
    bool lead(Soul s, bool in = false) { return host().core->lead(id(s), in) != 0; }
    /// A guest has it in his hand and drives it into the guard, and so does the copy of the host.
    Soul stabbed(int by, bool lets_go) {
        const Soul knife = lying(by, kJunk);
        REQUIRE(grab(by, knife));
        step(0.5);
        REQUIRE(until(1, [&] { return lead(knife); }));
        REQUIRE(world(by).stab(0, guard(), lets_go));
        world(0).goes_into_him(hosts(knife)->id, guard());
        return knife;
    }
    /// From now on: how often what the host has of it has stood otherwise, or was in nobody.
    struct Watch {
        Fight& g;
        Soul s;
        int on_rails = 0, out = 0, frames = 0;
        void operator()() {
            const Object* o = g.hosts(s);
            frames++;
            on_rails += !o || o->stand == Stand::Rails || o->stand == Stand::Parked;
            out += !o || o->sticks_in != g.guard();
        }
    };
    void watched(Watch& w, double seconds) {
        for (const double end = now + seconds; now < end;) one(), w();
    }
};

}  // namespace

/// The hand is seen where he is, so the host has to know for as long as somebody holds a blade in him, whoever that is. Not of one that only sticks in him.
TEST(Led_TheHostKnowsWhomAHandHoldsByABlade) {
    for (const int by : {0, 1}) {
        Fight g(3);
        Soul knife = 0;
        if (by == 0) {
            knife = g.lying(0, kJunk);
            REQUIRE(g.grab(0, knife));
            g.step(0.5);
            REQUIRE(g.world(0).stab(0, g.guard(), false));
        } else {
            knife = g.stabbed(by, false);
        }
        const auto said = [&](double seconds) {
            auto& all = g.world(0).led_by_blades;
            const int before = all[g.guard()];
            for (const double end = g.now + seconds; g.now < end;) {
                // What is dragged moves a little on the blade.
                Object* o = g.world(by).find_soul(knife);
                o->sticks_at.p.x += 0.001f * (int(g.now * 36) % 2 ? 1.0f : -1.0f);
                g.one();
            }
            CHECK_EQ(all.size(), size_t(1));
            return all[g.guard()] - before;
        };
        g.step(0.3);
        const int held = said(1);
        CHECK_MSG(held >= 20, "%d times in a second", held);
        g.world(by).release(0);
        g.step(0.5);
        CHECK_EQ(said(1), 0);
        for (const int other : {1, 2}) CHECK(g.world(other).led_by_blades.empty());
    }
}

TEST(Led_WhatSticksInHimStaysWhoeverGripsIt) {
    Fight g(3);
    const Soul knife = g.stabbed(1, true);
    Fight::Watch hosts{g, knife};
    g.watched(hosts, 0.6);
    // Anna has let go of it: it belongs to whom the guard belongs to.
    CHECK_EQ(int(g.owner(knife)), 0);
    CHECK(g.hosts(knife)->stand == Stand::Live);
    CHECK(g.place(knife).kind == Place::Kind::Free);
    g.order("it sticks in him");
    // Ben grips it, and has it in there too. At the host nothing has happened to it.
    REQUIRE(g.grab(2, knife));
    g.watched(hosts, 0.5);
    CHECK(g.holds(2, knife));
    CHECK_EQ(int(g.owner(knife)), 2);
    CHECK_EQ(g.world(2).adopted, 1);
    CHECK_EQ(g.world(2).find_soul(knife)->sticks_in, g.guard());
    CHECK(g.hosts(knife)->stand == Stand::Led);
    // Out of his hand into the host's, by the handle.
    REQUIRE(g.reach(0, knife));
    g.watched(hosts, 0.6);
    CHECK(g.holds(0, knife));
    CHECK(g.hosts(knife)->stand == Stand::Live);
    // And back into Anna's.
    REQUIRE(g.reach(1, knife));
    g.watched(hosts, 0.6);
    CHECK(g.holds(1, knife));
    CHECK_EQ(g.world(1).find_soul(knife)->sticks_in, g.guard());
    CHECK_EQ(hosts.on_rails, 0);
    CHECK_EQ(hosts.out, 0);
    // She draws it out.
    g.world(1).comes_out_of_him(g.thing(1, knife));
    g.world(0).comes_out_of_him(g.thing(0, knife));
    g.step(0.3);
    g.host().core->lead_no_more(g.id(knife));
    CHECK(!g.host().core->stuck(g.id(knife)));
    CHECK(g.hosts(knife)->stand == Stand::Parked);
    g.order("she has it in her hand");
}

TEST(Led_WhoLosesItLeavesItInHimForTheNextOne) {
    // Anna has her knife in somebody. Ben takes it out of her hand: it is in there for him now, and with her it comes out without a word, or he would bleed because it changes hands. Only
    // when he takes it in whom it is, it is out with that, and her machine says so: nothing sticks in him on his own.
    for (const int next : {2, 0}) {
        Fight g(3);
        const Soul knife = g.lying(1, kJunk);
        REQUIRE(g.grab(1, knife));
        g.step(0.5);
        REQUIRE(g.world(1).stab(0, g.guard(), false));
        g.step(0.3);
        REQUIRE(g.world(1).find_soul(knife)->sticks_in == g.guard());
        REQUIRE(g.reach(next, knife));
        g.step(0.6);
        REQUIRE(g.holds(next, knife));
        CHECK_EQ(g.world(1).left_in_him, next == 2 ? 1 : 0);  // the guard is the host's
        CHECK_EQ(g.world(next).find_soul(knife)->sticks_in, g.guard());
    }
}

TEST(Led_WhatIsOnTheBladeComesAlong) {
    // A piece of meat on a knife: whoever takes the one has the other as well, on the blade as before.
    for (const bool by_the_knife : {true, false}) {
        Fight g(3);
        const Soul knife = g.lying(1, kJunk), meat = g.lying(1, kJunk);
        World& anna = g.world(1);
        anna.goes_into(g.thing(1, knife), g.thing(1, meat));
        g.step(0.4);
        CHECK_EQ(g.host().core->stuck(g.id(knife)).body, g.id(meat));
        REQUIRE(g.grab(2, by_the_knife ? knife : meat));
        g.step(0.5);
        CHECK(g.holds(2, by_the_knife ? knife : meat));
        CHECK(g.owner(knife) == 2 && g.owner(meat) == 2);
        CHECK_EQ(g.world(2).find_soul(knife)->on_it, g.thing(2, meat));
        CHECK_EQ(g.world(2).adopted, 1);
        CHECK_EQ(anna.find_soul(knife)->on_it, Thing(0));
        CHECK(g.place(by_the_knife ? meat : knife).kind == Place::Kind::Free);
        // He pulls it off, and they are two things again.
        g.world(2).comes_off_the_blades(g.thing(2, meat));
        g.step(0.5);
        CHECK(!g.host().core->stuck(g.id(knife)));
        g.order("two things again");
    }
}

TEST(Led_WhatIsOnTheBladeComesOutOfHisHandWithIt) {
    // Ben has the knife with the meat on it in his hand, and somebody takes it out of there. From one hand into the other it stays on it when one plays alone.
    for (const int next : {0, 2}) {
        Fight g(3);
        const Soul knife = g.lying(1, kJunk), meat = g.lying(1, kJunk), other = g.lying(1, kJunk);
        REQUIRE(g.grab(1, knife));
        g.step(0.4);
        g.world(1).goes_into(g.thing(1, knife), g.thing(1, meat));
        g.step(0.6);
        REQUIRE(g.reach(next, knife));
        g.step(1);
        CHECK(g.holds(next, knife));
        CHECK_MSG(g.owner(meat) == next && g.world(next).find_soul(knife)->on_it == g.thing(next, meat), "the meat falls off");
        CHECK(g.place(meat).kind == Place::Kind::Free && g.owner(other) == 1);
        CHECK_EQ(g.world(next).adopted, 1);
        g.world(next).comes_off_the_blades(g.thing(next, meat));
        g.step(0.5);
        g.order("out of his hand");
    }
}

TEST(Led_ItStaysOnTheBladeWhenHeGoes) {
    // Knife and meat lie there and are his who goes now, or is cut off. The host gets one after the other, in the order in which they were made, and has them as they were.
    for (const bool knife_first : {true, false})
        for (const bool says_goodbye : {true, false}) {
            Fight g(3);
            Soul knife = knife_first ? g.lying(1, kJunk) : Soul{};
            const Soul meat = g.lying(1, kJunk);
            if (!knife_first) knife = g.lying(1, kJunk);
            g.world(1).goes_into(g.thing(1, knife), g.thing(1, meat));
            g.step(0.6);
            REQUIRE(g.host().core->stuck(g.id(knife)).body == g.id(meat));
            if (says_goodbye) {
                REQUIRE(g.until(2, [&] { return g.at(1).say_goodbye(); }));
                g.at(1).leave();
            } else {
                g.at(1).vanish();
            }
            g.step(2);
            CHECK(g.owner(knife) == 0 && g.owner(meat) == 0);
            CHECK_MSG(g.world(0).find_soul(knife)->on_it == g.thing(0, meat), "the meat falls off, the knife was made %s", knife_first ? "first" : "second");
            CHECK_EQ(g.world(0).adopted, 1);
        }
}

TEST(Led_HisKnifeComesOutOfWhatStays) {
    // Ben drives the knife in his hand into something that he has just touched, and in this moment the host goes on: it is not his yet, and stays in the old level. He takes his knife along, and must not
    // hang on that until the next one is there.
    Fight g(3);
    const Soul knife = g.lying(2, kJunk), meat = g.lying(1, kJunk);
    REQUIRE(g.grab(2, knife));
    g.step(0.5);
    const Thing here = g.thing(2, meat);
    REQUIRE(g.at(2).core->wake(here));
    g.world(2).goes_into(g.thing(2, knife), here);
    g.change_scene();
    REQUIRE(g.until(20, [&] { return g.everybody_in(); }));
    g.order("in the next level");
    CHECK(g.holds(2, knife));
    for (int p = 0; p < 3; p++) CHECK(g.world(p).crimes.empty());
}

TEST(Led_TwoKnivesInOnePiece) {
    Fight g(3);
    const Soul a = g.lying(1, kJunk), b = g.lying(1, kJunk), meat = g.lying(1, kJunk);
    for (const Soul knife : {a, b}) g.world(1).goes_into(g.thing(1, knife), g.thing(1, meat));
    g.step(0.6);
    REQUIRE(g.grab(2, b));
    g.step(0.6);
    CHECK(g.owner(a) == 2 && g.owner(b) == 2 && g.owner(meat) == 2);
    CHECK(g.world(2).find_soul(a)->on_it == g.thing(2, meat) && g.world(2).find_soul(b)->on_it == g.thing(2, meat));
}

TEST(Led_TwoGripKnifeAndMeatAtOnce) {
    // One the knife, the other one the meat, up to five frames later. Whoever is first has both, or each has his own; nobody has a thing twice.
    for (int later = 0; later < 6; later++) {
        Fight g(3);
        const Soul knife = g.lying(0, kJunk), meat = g.lying(0, kJunk);
        g.world(0).goes_into(g.thing(0, knife), g.thing(0, meat));
        g.step(0.6);
        g.grab(1, knife);
        for (int i = 0; i < later; i++) g.one();
        g.grab(2, meat);
        g.step(1);
        g.order("two at once");
        for (int p = 0; p < 3; p++) CHECK(g.world(p).crimes.empty());
    }
}

TEST(Led_WhoComesLateHasBoth) {
    Fight g(2);
    const Soul knife = g.lying(1, kJunk), meat = g.lying(1, kJunk);
    g.world(1).goes_into(g.thing(1, knife), g.thing(1, meat));
    g.step(0.6);
    g.join(2);
    REQUIRE(g.until(20, [&] { return g.everybody_in(); }));
    g.world(2).release(0);
    g.step(3);
    REQUIRE(g.until(2, [&] { return g.grab(2, knife); }));
    g.step(0.6);
    CHECK(g.owner(knife) == 2 && g.owner(meat) == 2);
    CHECK_EQ(g.world(2).find_soul(knife)->on_it, g.thing(2, meat));
}

TEST(Led_TheMeatIsUsedUp) {
    // Eaten, ground or burst while the knife is in it: whoever takes the knife then has the knife.
    for (const int whose : {0, 1}) {
        Fight g(3);
        const Soul knife = g.lying(whose, kJunk), meat = g.lying(whose, kJunk);
        g.world(whose).goes_into(g.thing(whose, knife), g.thing(whose, meat));
        g.step(0.6);
        g.world(whose).use_up(g.thing(whose, meat), "burst");
        g.step(0.5);
        REQUIRE(g.grab(2, knife));
        g.step(0.6);
        CHECK(g.holds(2, knife));
        g.order("only the knife is left");
    }
}

TEST(Led_WhatAnEnemyHasStaysWithHim) {
    // The host's knife is in something that an enemy has on him. Who draws it out has the knife, and nothing of the enemy's.
    Fight g(2);
    const Soul knife = g.lying(0, kJunk), his = g.lying(0, kJunk);
    const EntityId enemy = g.guard();
    g.world(0).enemy_takes(g.thing(0, his), enemy);
    REQUIRE(g.host().core->with_enemy(g.thing(0, his), enemy, Place::Kind::EnemyHand, 0, {}));
    g.step(0.3);
    g.world(0).goes_into(g.thing(0, knife), g.thing(0, his));
    g.step(0.3);
    REQUIRE(g.grab(1, knife));
    g.step(0.5);
    CHECK(g.holds(1, knife));
    CHECK_EQ(int(g.owner(his)), 0);
    CHECK_EQ(g.place(his).of, enemy);
}

TEST(Led_WhatSomebodyElseTakesComesOffMyBlade) {
    // Anna has the knife in her hand, and Ben takes the meat off it: it does not lead her by the knife. The same when what is on it belongs to somebody else already.
    Fight g(3);
    const Soul knife = g.lying(1, kJunk), meat = g.lying(1, kJunk);
    REQUIRE(g.grab(1, knife));
    g.step(0.3);
    g.world(1).goes_into(g.thing(1, knife), g.thing(1, meat));
    g.step(0.3);
    REQUIRE(g.grab(2, meat));
    g.step(0.5);
    CHECK(g.holds(1, knife) && g.holds(2, meat));
    CHECK_EQ(g.world(1).came_off, 1);
    CHECK_EQ(g.world(2).adopted, 0);
    g.order("each has his own");
}

TEST(Led_WhatIsOnABladeInAStranger) {
    // Anna's knife has a piece of meat on it, and with that she stabs somebody whom only she has, or one whom ben has not found. In whom it is counts before in what, and the meat is not taken for somebody:
    // ben can have the meat, and the knife stays in there. When it is out again the two belong together as before.
    for (const bool her_own : {true, false})
        for (const bool takes_the_meat : {true, false}) {
            Fight g(3);
            const EntityId him = g.guard();
            for (int i = 0; i < 3; i++) g.world(i).persons = {him};
            g.world(2).strangers = {him};
            const Soul knife = g.lying(1, kJunk), meat = g.lying(1, kJunk);
            REQUIRE(g.grab(1, knife));
            g.step(0.5);
            g.world(1).goes_into(g.thing(1, knife), g.thing(1, meat));
            g.step(0.5);
            CHECK_EQ(g.host().core->stuck(g.id(knife)).body, g.id(meat));
            REQUIRE(g.world(1).stab(0, her_own ? World::kMyOwn : him, false));
            g.step(0.5);
            CHECK_EQ(g.host().core->stuck(g.id(knife)).body, her_own ? EntityId(rep::kNoEntity) : him);
            CHECK(g.world(2).pictures(knife) == 0 && !g.world(2).has_handle(g.id(knife)));
            if (her_own) CHECK(g.world(0).pictures(knife) == 0 && !g.lead(knife) && !g.lead(knife, true));
            if (takes_the_meat) {
                REQUIRE(g.grab(2, meat));
                g.step(0.5);
                CHECK(g.holds(2, meat) && g.owner(knife) == 1);
                CHECK(g.world(1).came_off == 1 && g.world(1).find_soul(knife)->sticks_in != 0 && g.world(2).adopted == 0);
            }
            g.world(1).comes_out_of_him(g.thing(1, knife));
            g.step(0.5);
            CHECK_EQ(g.host().core->stuck(g.id(knife)).body, takes_the_meat ? EntityId(rep::kNoEntity) : g.id(meat));
            CHECK(g.world(2).pictures(knife) == 1);
            if (!takes_the_meat) g.world(1).comes_off_the_blades(g.thing(1, meat)), g.step(0.5);
            g.order("out of him");
            for (int p = 0; p < 3; p++) CHECK(g.world(p).crimes.empty());
        }
}

TEST(Led_InTheHubItStaysHis) {
    // There it has come out of his stash, and changes hands only when it is gripped, also when it sticks in one of the people. The host would only have borrowed it, and would have given it back and
    // taken it again in every frame.
    Rules r{.hub = true, .enemies = 1};
    r.blades = true;
    Fight g(r);
    // It is in him at the same place on both machines.
    const auto stabbed = [&] {
        const Soul it = g.stabbed(1, true);
        g.hosts(it)->sticks_at = g.world(1).find_soul(it)->sticks_at;
        g.step(0.3);
        return it;
    };
    const Soul knife = stabbed();
    Fight::Watch hosts{g, knife};
    int not_his = 0, not_free = 0;
    for (const double end = g.now + 3; g.now < end;) {
        g.one(), hosts();
        not_his += g.owner(knife) != 1;
        not_free += g.place(knife).kind != Place::Kind::Free;
    }
    CHECK_MSG(not_his == 0 && not_free == 0, "in %d of %d frames it is the host's, and in %d in a hand", not_his, hosts.frames, not_free);
    CHECK(hosts.on_rails == 0 && hosts.out == 0);
    CHECK_EQ(g.world(1).find_soul(knife)->sticks_in, g.guard());
    g.order("it sticks in him");
    // The host's player pulls it out.
    REQUIRE(g.grab(0, knife));
    g.watched(hosts, 0.5);
    CHECK(g.holds(0, knife) && g.owner(knife) == 0);
    CHECK(hosts.on_rails == 0 && hosts.out == 0);
    g.world(0).comes_out_of_him(g.thing(0, knife));
    g.step(0.3);
    g.order("she has it in her hand");
    // And once more: as long as nobody grips it, it is his.
    const Soul other = stabbed();
    CHECK_EQ(int(g.owner(other)), 1);
}

TEST(Led_OutOfSomebodyOfHerOwnNobodyIsStruck) {
    // Anna has found somebody whom the host has not, and stabs him where a guard stands behind him. At the host nobody is there to stop the knife, and nobody sees it: it would go on into the guard. So nobody
    // leads it as long as it is in there, and what it does over there her own game says.
    for (const bool lets_go : {false, true})
        for (const bool in_the_guard : {false, true}) {
            Fight g(3);
            const Soul knife = g.lying(1, kJunk);
            REQUIRE(g.grab(1, knife));
            g.step(0.5);
            REQUIRE(g.until(1, [&] { return g.lead(knife); }));
            REQUIRE(g.world(1).stab(0, World::kMyOwn, lets_go));
            if (in_the_guard) g.world(0).goes_into_him(g.hosts(knife)->id, g.guard());
            REQUIRE(g.until(1, [&] { return g.hosts(knife)->stand != Stand::Led; }));
            CHECK(g.hosts(knife)->sticks_in == rep::kNoEntity);
            for (int i = 0; i < 60; i++) {
                g.one();
                CHECK(!g.lead(knife) && !g.lead(knife, true));
            }
            CHECK(g.hosts(knife)->stand == Stand::Parked);
            CHECK(g.world(0).pictures(knife) == 0 && g.world(2).pictures(knife) == 0 && !g.world(0).has_handle(g.id(knife)));
            CHECK(!g.host().core->stuck(g.id(knife)));
            CHECK_EQ(int(g.owner(knife)), 1);
            g.order("it sticks in her own one");
            // It is out: from now on it is a knife like any other.
            if (lets_go) REQUIRE(g.grab(1, knife));
            g.world(1).comes_out_of_him(g.thing(1, knife));
            CHECK(g.until(1, [&] { return g.lead(knife); }));
            g.host().core->lead_no_more(g.id(knife));
            g.order("she has it in her hand");
        }
}

TEST(Led_HerHandDrivesItInToTheEnd) {
    // She says at once that her hand is open, and what her hand wants is shown here some hundredths of a second later. Until then it is hers.
    Fight g;
    const Soul knife = g.lying(1, kJunk);
    REQUIRE(g.grab(1, knife));
    g.step(0.5);
    REQUIRE(g.until(1, [&] { return g.lead(knife); }));
    g.host().core->pulled(g.id(knife), true);
    REQUIRE(g.world(1).stab(0, g.guard(), true));
    g.world(0).goes_into_him(g.hosts(knife)->id, g.guard());
    REQUIRE(g.until(1, [&] { return g.place(knife).kind == Place::Kind::Free; }));
    g.step(0.3);
    CHECK_EQ(int(g.owner(knife)), 1);
    CHECK(g.hosts(knife)->stand == Stand::Led);
    g.host().core->pulled(g.id(knife), false);
    g.step(0.1);
    CHECK_EQ(int(g.owner(knife)), 0);
    CHECK(g.hosts(knife)->stand == Stand::Live && g.hosts(knife)->sticks_in == g.guard());
    g.order("it sticks in him");
}

TEST(Led_WithoutACopyHeGetsTheCutWhenSheLetsGo) {
    // Nobody leads it: her strokes have counted as they were told, and there is no joint at the host. When she lets go he makes one, silently.
    Fight g;
    const Soul knife = g.lying(1, kJunk);
    REQUIRE(g.grab(1, knife));
    g.step(0.5);
    REQUIRE(g.world(1).stab(0, g.guard()));
    g.step(0.1);
    CHECK_EQ(g.host().core->stuck(g.id(knife)).body, g.guard());
    CHECK(g.until(1, [&] { return g.owner(knife) == 0; }));
    CHECK_EQ(g.world(0).adopted, 1);
    CHECK_EQ(g.hosts(knife)->sticks_in, g.guard());
    g.order("it sticks in him");
    // What lies beside him belongs to whoever has put it there.
    const Soul other = g.lying(1, kJunk);
    CHECK_EQ(int(g.owner(other)), 1);
}

TEST(Led_WhoIsSoonerThanTheCopyHasItInHimAlready) {
    // She has stabbed him while nothing of it stood here, or has switched "items" off and on with it in her hand: her stroke has counted, and he is not stabbed once more.
    for (const bool says_so : {false, true}) {
        Fight g;
        const Soul knife = g.lying(1, kJunk);
        REQUIRE(g.grab(1, knife));
        g.step(0.5);
        REQUIRE(g.world(1).stab(0, g.guard(), false));
        g.step(0.2);
        REQUIRE(g.until(1, [&] { return g.lead(knife, says_so); }));
        CHECK_EQ(g.world(0).adopted, says_so ? 1 : 0);
        CHECK_EQ(g.hosts(knife)->sticks_in, says_so ? g.guard() : rep::kNoEntity);
    }
}

TEST(Led_NoHandFindsItWhileItChangesHands) {
    // Ben has a knife in his hand, and what stands for it at the host is led and unseen. Carl takes it out of his hand. For a moment it is Carl's and he has not said yet that he has it: also then the
    // hand of the host's player finds no knife there that she does not see.
    Fight g(3);
    const Soul knife = g.lying(1, kJunk);
    REQUIRE(g.grab(1, knife));
    g.step(0.5);
    REQUIRE(g.until(1, [&] { return g.lead(knife); }));
    g.step(0.1);
    CHECK(g.hosts(knife)->stand == Stand::Led && g.hosts(knife)->shut);
    REQUIRE(g.reach(2, knife));
    int found = 0, led = 0;
    for (const double end = g.now + 1; g.now < end;) {
        g.one();
        const Object* o = g.hosts(knife);
        if (!o || o->stand != Stand::Led) continue;
        led++, found += !o->shut;
    }
    CHECK(g.holds(2, knife) && g.owner(knife) == 2);
    CHECK_MSG(led > 10 && found == 0, "in %d of %d frames a hand finds it", found, led);
    g.host().core->lead_no_more(g.id(knife));
    g.order("in his hand");
}

TEST(Led_OneSeesTheCopyOnlyWhereItHasMetSomebody) {
    Fight g;
    const Soul knife = g.lying(1, kJunk);
    REQUIRE(g.grab(1, knife));
    g.order("in her hand");
    CHECK(g.hosts(knife)->stand == Stand::Parked);
    REQUIRE(g.until(1, [&] { return g.lead(knife); }));
    const auto sees = [&] { return std::pair(g.world(0).ghost_shown(g.id(knife)), !g.hosts(knife)->unseen); };
    g.order("led");
    CHECK(sees() == std::pair(true, false));
    // Nobody can take it by the thing itself: that would tear it away from her. He finds its handle.
    CHECK(g.hosts(knife)->shut);
    CHECK(g.world(0).has_handle(g.id(knife)));
    CHECK(g.hosts(knife)->passes);
    g.host().core->show_led(g.id(knife), true);
    g.order("it has met him");
    CHECK(sees() == std::pair(false, true));
    CHECK(g.world(0).has_handle(g.id(knife)));
    g.host().core->show_led(g.id(knife), false);
    g.order("and not any more");
    CHECK(sees() == std::pair(true, false));
    g.host().core->lead_no_more(g.id(knife));
    g.order("nobody leads it");
    CHECK(g.hosts(knife)->stand == Stand::Parked && !g.hosts(knife)->unseen);
    // Only the host has enemies, and what is his own nobody leads.
    CHECK_EQ(g.at(1).core->lead(g.id(knife)), Thing(0));
    const Soul own = g.lying(0, kJunk);
    CHECK(!g.lead(own));
}

/// Anna works on her knife, which has just left her hand and is led still, and the host's player grips it. He does not get it, and his hand is off it: with that it is led as before,
/// and is not left standing where it is.
TEST(Led_AGripThatIsRefusedDoesNotEndIt) {
    Fight g;
    const Soul knife = g.lying(1, kJunk);
    REQUIRE(g.grab(1, knife));
    g.step(0.5);
    REQUIRE(g.until(1, [&] { return g.lead(knife); }));
    g.world(1).release(0);
    REQUIRE(g.at(1).core->secure(g.thing(1, knife)));
    REQUIRE(g.until(0.3, [&] { return g.place(knife).kind == Place::Kind::Hand && g.place(knife).hands == 0; }));
    REQUIRE(g.hosts(knife)->stand == Stand::Led && !g.hosts(knife)->shut);
    REQUIRE(g.grab(0, knife));
    g.one();
    CHECK(!g.holds(0, knife) && g.owner(knife) == 1);
    CHECK(g.hosts(knife)->stand == Stand::Led);
    g.host().core->lead_no_more(g.id(knife));
    g.order("nobody leads it");
    CHECK(g.hosts(knife)->stand != Stand::Led);
}

/// Enemies who look for a weapon, and a dispenser that waits until the last one has been carried away, know only the thing that stands here.
TEST(Led_WhoAsksHearsInWhoseHandItIs) {
    Fight g(3);
    const Soul knife = g.lying(1, kJunk);
    g.order("it lies there");
    const auto at = [&](int who) {
        const Object* o = g.world(who).find_soul(knife);  // Ben may have nothing but a picture of it
        return o ? g.at(who).core->in_a_friends_hand(o->id) : std::nullopt;
    };
    for (int i = 0; i < 3; i++) CHECK(!at(i));
    REQUIRE(g.grab(1, knife));
    g.step(0.5);
    const auto seen = [&](int who) { return at(who) && distance(at(who)->p, g.world(1).find_soul(knife)->pose.p) < 0.4f; };
    CHECK(g.hosts(knife)->stand == Stand::Parked && seen(0) && !at(1));
    REQUIRE(g.until(1, [&] { return g.lead(knife); }));
    g.step(0.2);
    CHECK(g.hosts(knife)->stand != Stand::Parked && seen(0));  // awake, and in her hand all the same
    g.host().core->lead_no_more(g.id(knife));
    g.world(1).release(0);
    REQUIRE(g.until(3, [&] { return !at(0) && !at(2); }));
    g.order("it lies there again");
    CHECK(!g.at(0).core->in_a_friends_hand(0));
}

TEST(Led_AllOfAGunIsThere) {
    // The pictures of its parts are ready one after the other, and each time what was ready went out of the object on rails, with its shape. That is parked in the end, and wakes up whole.
    int in_parts = 0;
    for (u64 seed = 1; seed < 12; seed++) {
        Fight g({.seed = seed, .enemies = 1, .blades = true});
        const Soul gun = g.lying(1, kGun), magazine = g.lying(1, kMagazine), sight = g.lying(1, kSight);
        const Soul all[] = {gun, magazine, sight};
        REQUIRE(g.grab(1, gun, 1) && g.grab(1, magazine, 0));
        g.step(0.3);
        REQUIRE(g.world(1).join(0, g.thing(1, gun)));
        g.world(1).release(0);
        REQUIRE(g.grab(1, sight, 0));
        g.step(0.3);
        REQUIRE(g.world(1).join(0, g.thing(1, gun)));
        g.world(1).release(0), g.world(1).release(1);
        g.order("a gun with a magazine and a sight lies there");
        g.world(0).mischief.slowest_ghost = 40;
        const auto whole = [&](const char* when) {
            for (Soul s : all) CHECK_MSG(g.hosts(s) && !g.hosts(s)->hidden && !g.hosts(s)->unseen, "%s: #%u is not there at the host", when, s);
        };
        // Its picture is new each time: it goes when it has not been needed for a while.
        g.step(8);
        REQUIRE(g.grab(1, gun));
        g.order("she has it in her hand");
        const auto away = std::ranges::count_if(all, [&](Soul s) { return g.hosts(s)->hidden; });
        in_parts += away > 0 && away < 3;
        REQUIRE(g.until(1, [&] { return g.lead(gun); }));
        for (Soul s : all) CHECK(!g.hosts(s)->hidden && g.hosts(s)->unseen);
        g.host().core->show_led(g.id(gun), true);
        g.step(0.2);
        whole("it has met somebody");
        g.host().core->show_led(g.id(gun), false);
        g.host().core->lead_no_more(g.id(gun));
        g.order("nobody leads it");
        g.world(1).release(0);
        g.order("she has laid it down");
        whole("it lies there");
        REQUIRE(g.grab(0, gun));
        g.order("the host has it");
        whole("the host has it");
    }
    CHECK_MSG(in_parts > 3, "only %d times one part of it was away before the others", in_parts);
}

TEST(Led_ItStandsHereBeforeHeStrikes) {
    // She comes with it in her hand, and the host has never had it lying before him.
    Fight g;
    const auto made = [&](u16 def) {
        const Thing t = g.make(1, def);
        g.one();  // in the frame of its birth nobody grips it
        REQUIRE(g.world(1).grab(def == kGun, t));
        const Soul s = g.world(1).find(t)->soul;
        g.step(1);
        return s;
    };
    const Soul knife = made(kJunk);
    CHECK(g.hosts(knife) && g.hosts(knife)->stand == Stand::Parked);
    CHECK(g.lead(knife));
    // To build a gun takes so long that he would see it.
    const Soul gun = made(kGun);
    CHECK(!g.hosts(gun));
    CHECK(!g.lead(gun));
    g.world(0).black = true;
    g.step(0.5);
    CHECK(g.hosts(gun) && g.hosts(gun)->stand == Stand::Parked);
    CHECK(g.lead(gun));
    g.world(0).black = false;
    g.order("both are there");
    g.host().core->lead_no_more(g.id(knife)), g.host().core->lead_no_more(g.id(gun));
    g.world(1).release(1);
    g.order("she has put it down");
}

TEST(Led_WhatHeBringsIsHereBeforeHim) {
    // They go to the next level. The host is there first, and when she sees it her friend is still on his way: to build his gun then would be felt.
    int played = 0;
    for (u64 seed = 1; seed < 40 && played < 4; seed++) {
        Fight g({.seed = seed, .loose = 0, .keyed = 0, .enemies = 1, .blades = true});
        const Soul gun = g.lying(1, kGun), magazine = g.lying(1, kMagazine), knife = g.lying(1, kJunk);
        REQUIRE(g.grab(1, gun, 1) && g.grab(1, magazine, 0));
        g.step(0.3);
        REQUIRE(g.world(1).join(0, g.thing(1, gun)));
        g.world(1).release(0);
        REQUIRE(g.grab(1, knife, 0));
        g.order("he has a gun and a knife");
        g.world(0).black = true;
        g.change_scene();
        REQUIRE(g.until(20, [&] { return g.host().playing() && g.host().core->announced(); }));
        // She sees nothing for a moment.
        const auto he_is_here = [&] { return g.at(1).playing() && g.host().registry->find(g.entity(gun)); };
        g.until(0.4, he_is_here);
        g.world(0).black = false;
        if (he_is_here()) continue;
        played++;
        const int made = g.world(0).builds;
        CHECK(made >= 2);
        REQUIRE(g.until(20, he_is_here));
        g.order("he is there, too");
        CHECK(g.holds(1, gun));
        CHECK_EQ(g.world(0).builds, made);
        for (Soul s : {gun, knife}) {
            CHECK_MSG(g.until(1, [&] { return g.lead(s); }), "what he has brought is not here");
            g.host().core->lead_no_more(g.id(s));
        }
        g.world(1).release(1), g.world(1).release(0);
        g.order("he has laid both down");
    }
    CHECK_EQ(played, 4);
}

TEST(Led_WhoDoesNotComeBringsNothing) {
    Fight g({.loose = 0, .keyed = 0, .enemies = 1, .blades = true});
    const Soul knife = g.lying(1, kJunk);
    REQUIRE(g.grab(1, knife));
    g.order("he has a knife");
    g.world(0).black = true;
    g.change_scene();
    REQUIRE(g.until(20, [&] { return g.host().playing() && g.host().core->announced(); }));
    g.at(1).vanish();
    g.step(0.5);
    g.world(0).black = false;
    const auto stands = [&] {
        int n = 0;
        for (auto& [id, o] : g.world(0).objects()) n += !o->doomed && o->soul == knife;
        return n;
    };
    CHECK_EQ(stands(), 1);
    g.run(100);
    CHECK_EQ(stands(), 0);
}

TEST(Led_AnOlderContentIsGoodEnough) {
    Fight g;
    const Soul knife = g.stabbed(1, false);
    // Something about it changes in her hand, and she says so.
    g.world(1).find_soul(knife)->laser = true;
    const u64 was = g.host().core->identity_of(g.id(knife));
    REQUIRE(g.until(7, [&] { return g.host().core->identity_of(g.id(knife)) != was; }));
    const Thing copy = g.hosts(knife)->id;
    Fight::Watch hosts{g, knife};
    g.watched(hosts, 1);
    CHECK_EQ(g.hosts(knife)->id, copy);
    CHECK_EQ(hosts.on_rails + hosts.out, 0);
    // She lets go: a new one is made as it is now, and takes over the cut.
    g.world(1).stab(0, g.guard());
    g.step(1);
    CHECK(g.hosts(knife)->id != copy);
    CHECK_EQ(g.world(0).handed_over, 1);
    CHECK_EQ(g.hosts(knife)->sticks_in, g.guard());
    CHECK_EQ(int(g.owner(knife)), 0);
    g.order("the new one sticks in him");
}

TEST(Led_TheNextMagazineMakesNoOtherGunOfIt) {
    // It was built while the picture was black. In the fight she takes the magazine out and puts the next one in, and there is no such moment again.
    int played = 0;
    for (u64 seed = 1; seed < 30 && played < 4; seed++) {
        Fight g({.seed = seed, .loose = 0, .keyed = 0, .enemies = 1, .blades = true});
        const Soul gun = g.lying(1, kGun), first = g.lying(1, kMagazine), second = g.lying(1, kMagazine);
        REQUIRE(g.grab(1, gun, 1) && g.grab(1, first, 0));
        g.step(0.3);
        REQUIRE(g.world(1).join(0, g.thing(1, gun)));
        g.world(1).release(0);
        g.world(0).black = true;
        g.order("she has a gun with a magazine");
        g.world(0).black = false;
        REQUIRE(g.hosts(gun));
        const Thing copy = g.hosts(gun)->id;
        const auto part = [&](Soul s) -> Object* {
            const Object* o = g.world(0).find(copy);
            for (Thing t : o && o->group ? *o->group : std::vector<Thing>{})
                if (g.world(0).find(t)->soul == s) return g.world(0).find(t);
            return nullptr;
        };
        REQUIRE(part(first));
        const auto strikes = [&](const char* when, bool with_the_first) {
            CHECK_MSG(g.until(1, [&] { return g.lead(gun); }), "%s it is not led", when);
            CHECK_EQ(g.hosts(gun)->id, copy);
            g.host().core->show_led(g.id(gun), true);
            g.step(0.1);
            CHECK_MSG(part(first) && part(first)->hidden != with_the_first && !part(first)->unseen, "%s the magazine with which it was built is %s", when, with_the_first ? "missing" : "in it still");
        };
        const auto over = [&] { g.host().core->lead_no_more(g.id(gun)); };
        strikes("as she has brought it", true);
        // Now, while it is led.
        if (!g.world(1).split(1) || !g.holds(1, gun)) continue;
        played++;
        g.step(0.5);
        strikes("without a magazine", false);
        over();
        g.order("she has taken it out");
        REQUIRE(g.grab(1, second, 0));
        g.step(0.3);
        REQUIRE(g.world(1).join(0, g.thing(1, gun)));
        g.world(1).release(0);
        g.order("she has put the next one in");
        strikes("with the next magazine", false);
        // That is a picture, and hangs on the gun, wherever somebody has stopped it.
        const Pose stopped{{3, 1, 3}, axis_angle({0, 1, 0}, 1)};
        g.world(0).move(copy, stopped);
        g.one();
        const Pose beside = relative(g.world(1).pose(g.thing(1, gun)), g.world(1).pose(g.thing(1, second)));
        CHECK(g.world(0).ghost_shown(g.id(second)));
        CHECK_MSG(distance(g.world(0).ghost_at(g.id(second)).p, (stopped * beside).p) < 0.02f, "the magazine hangs %.2f m beside its gun", double(distance(g.world(0).ghost_at(g.id(second)).p, (stopped * beside).p)));
        over();
        g.order("nobody leads it");
        // When there is time it is made as it is now, and only once.
        g.world(0).black = true;
        g.step(0.5);
        CHECK(g.hosts(gun)->id != copy);
        const Thing now = g.hosts(gun)->id;
        g.step(8);
        CHECK_EQ(g.hosts(gun)->id, now);
        g.world(0).black = false;
        CHECK(g.lead(gun));
        over();
        g.world(1).release(1);
        g.order("she has laid it down");
    }
    CHECK_EQ(played, 4);
}

TEST(Led_WhatIsInHisHolsterIsSeenThere) {
    // His knife sticks in somebody, his hand opens in front of his chest and the sling catches it. What stands here is in that one still.
    Fight g({.seed = 5, .loose = 0, .keyed = 0, .enemies = 1, .blades = true});
    const Soul knife = g.lying(1, kJunk);
    REQUIRE(g.grab(1, knife, 1));
    g.step(0.3);
    REQUIRE(g.until(3, [&] { return g.lead(knife); }));
    const Thing copy = g.hosts(knife)->id;
    g.host().core->show_led(g.id(knife), true);
    g.step(0.1);
    REQUIRE(g.world(1).store(1, 0));
    g.step(0.5);
    REQUIRE(g.world(0).find(copy));
    g.world(0).move(copy, {{3, 1, 3}, {}});
    g.one();
    REQUIRE(g.world(0).ghost_shown(g.id(knife)));
    CHECK_MSG(distance(g.world(0).ghost_at(g.id(knife)).p, {3, 1, 3}) > 0.5f, "it is seen where he has struck, and not in his holster");
}

TEST(Led_ABayonetMakesAnotherWeaponOfIt) {
    // What she has put on it cuts, and what stands here does not: then her strokes count as she tells them.
    Fight g;
    g.world(0).bayonets = true;
    const Soul gun = g.lying(1, kGun), bayonet = g.lying(1, kSight);
    REQUIRE(g.grab(1, gun, 1) && g.grab(1, bayonet, 0));
    g.order("she has both");
    REQUIRE(g.until(1, [&] { return g.lead(gun); }));
    g.host().core->lead_no_more(g.id(gun));
    REQUIRE(g.world(1).join(0, g.thing(1, gun)));
    g.world(1).release(0);
    g.order("it is on the gun");
    CHECK(!g.until(1, [&] { return g.lead(gun); }));
    g.world(0).black = true;
    g.step(0.5);
    CHECK(g.until(1, [&] { return g.lead(gun); }));
    g.host().core->lead_no_more(g.id(gun));
}

TEST(Led_WhatHeHasPutAwayStrikesAsItDid) {
    // A gun that has fired in her hand is another one than what stands here, and it still has a butt.
    Fight g;
    const Soul gun = g.revolver(1, 3);
    REQUIRE(g.grab(1, gun));
    g.step(0.5);
    const Thing copy = g.hosts(gun)->id;
    REQUIRE(g.world(1).fire(0));
    g.step(7);
    REQUIRE(g.hosts(gun));
    CHECK_EQ(g.hosts(gun)->id, copy);
    REQUIRE(g.until(1, [&] { return g.lead(gun); }));
    g.host().core->lead_no_more(g.id(gun));
    g.world(1).release(0);
    g.order("she has put it down");
    CHECK(g.hosts(gun)->id != copy);
}

TEST(Led_SheIsGoneWithItInHim) {
    for (const bool says_so : {false, true}) {
        Fight g(3);
        const Soul knife = g.stabbed(1, false);
        g.step(0.3);
        Fight::Watch hosts{g, knife};
        if (says_so) {
            for (int i = 0; i < 300 && !g.at(1).say_goodbye(); i++) g.one(), hosts();
            g.at(1).leave();
        } else {
            g.at(1).vanish();
        }
        REQUIRE(g.until(12, [&] { return hosts(), g.host().registry->phase(1) == rep::PeerPhase::Absent; }));
        g.watched(hosts, 1);
        CHECK_EQ(hosts.on_rails, 0);
        CHECK_EQ(hosts.out, 0);
        CHECK_EQ(int(g.owner(knife)), 0);
        CHECK(g.hosts(knife)->stand == Stand::Live);
        g.order("it is still in him");
    }
}

TEST(Led_TheSessionIsOver) {
    Fight g;
    const Soul knife = g.stabbed(1, false);
    g.step(0.3);
    g.close_the_game();
    CHECK(g.hosts(knife) && g.hosts(knife)->stand == Stand::Live);
    CHECK_EQ(g.hosts(knife)->sticks_in, g.guard());
}

TEST(Led_TheCutAsBytes) {
    net::Random r(5);
    for (int i = 0; i < 2000; i++) {
        const Stuck a{rep::EntityId(1 + r.below(1 << 20) * 8), u8(r.below(4)), rep::EntityId(1 + r.below(1 << 20) * 8), u8(r.below(100)), r.below(2) != 0};
        std::vector<u8> bytes;
        write(bytes, a);
        CHECK(bytes.size() <= 10);
        Stuck b;
        const bool whole = read(bytes, b);
        if (whole) CHECK(a == b);
        bytes.pop_back();
        CHECK(!read(bytes, b) && !b);
    }
    std::vector<u8> none;
    write(none, Stuck{});
    CHECK(none.empty());
    Stuck b{7, 1, 7, 0, true};
    CHECK(read(none, b) && !b);
}

}  // namespace coop::items
