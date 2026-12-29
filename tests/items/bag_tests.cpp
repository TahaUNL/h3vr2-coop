// A friend's open bag: what is seen in it, what is changed in it, and hands that reach into it.
#include <algorithm>
#include <functional>

#include "game/schema.hpp"
#include "party.hpp"
#include "testing.hpp"

namespace coop::items {

namespace {

struct Hall : Party {
    explicit Hall(int players = 3, Rules r = {}, int keyed = 0) : Party(with(r, players, keyed)) {
        REQUIRE_MSG(until(20, [&] { return everybody_in(); }), "not everybody has come into the world");
        for (int p = 0; p < players; p++) world(p).release(0);
        order("in the beginning");
    }
    static Rules with(Rules r, int players, int keyed) {
        r.players = players;
        r.loose = r.enemies = 0;
        r.keyed = keyed;
        if (r.way.latency == rep::Way{}.latency) r.way = {.latency = 0.04};
        return r;
    }
    World& world(int i) { return *at(i).world; }
    /// All is as it has to be after a quiet moment.
    void order(const char* when) {
        run(3.5);
        check_quiet();
        REQUIRE_MSG(ok(), "%s:%s", when, report().c_str());
    }
    /// The same while something hangs on what is in a hand, and that is never quite still.
    void goes_on(const char* when) {
        run(1.5);
        REQUIRE_MSG(ok(), "%s:%s", when, report().c_str());
    }
    bool grab(int who, Soul s, int hand = 0) { return world(who).grab(hand, thing(who, s)); }
    bool holds(int who, Soul s) {
        World& w = world(who);
        const Object* o = w.find_soul(s, true);
        if (!o) return false;
        std::vector<Thing> group;
        w.group(o->id, group);
        for (int h = 0; h < 2; h++)
            for (Thing t : w.in_hand(h))
                if (std::find(group.begin(), group.end(), t) != group.end()) return true;
        return false;
    }
    PeerId owner(Soul s) { return host().registry->find(entity(s))->owner; }
    Soul lying(int machine, u16 def) { return world(machine).find(make(machine, def))->soul; }
    /// This one has an open bag in his right hand, and these things are in it.
    Soul open_bag(int who, std::vector<u16> defs, std::vector<Soul>& in) {
        const Soul bag = lying(who, kBag);
        in.clear();
        for (u16 def : defs) in.push_back(lying(who, def));
        order("all of it lies there");
        for (Soul s : in) {
            REQUIRE(grab(who, s));
            run(0.3);
            REQUIRE(world(who).put_in_bag(0, thing(who, bag)));
            run(0.3);
        }
        REQUIRE(grab(who, bag, 1));
        run(0.3);
        REQUIRE(world(who).open_bag(1));
        order("he holds it open");
        return bag;
    }
    /// What stands for the bag on this machine, if it is a real one that is seen.
    Object* real_bag(int machine, Soul bag) {
        Object* o = world(machine).find_soul(bag);
        return o && o->stand != Object::Stand::Parked ? o : nullptr;
    }
    /// His hand closes around this one in the bag, as he sees it. `one`: with the trigger, one off a stack.
    bool reach_for(int who, Soul bag, Soul s, int hand = 0, bool one = false) {
        World& w = world(who);
        const Object* b = w.find_soul(bag);
        if (!b) return false;
        for (size_t i = 0; i < b->stored.size(); i++) {
            std::vector<Thing> group;
            w.group(b->stored[i], group);
            for (Thing t : group)
                if (w.find(t)->soul == s) return one ? w.take_one_from_bag(hand, b->id, i) : w.take_from_bag(hand, b->id, i);
        }
        return false;
    }
    /// How often it is there for real, on all machines together.
    int there(Soul s) {
        std::map<Soul, int> all;
        for (auto& m : machines)
            if (m) m->world->souls(all);
        return all[s];
    }
    /// The bag, and what is in it by the word of its owner.
    bool told_in(Soul bag, Soul s) {
        const rep::Entity* e = host().registry->find(entity(bag));
        Content c;
        if (!e || !read(e->state(game::item_state::kContent), e->id, c)) return false;
        std::map<Soul, int> all;
        World::count_souls(c.payload, all);
        return all[s] > 0;
    }
    /// So many items of the host's registry are this one.
    int told_beside(Soul s) {
        int n = 0;
        host().registry->each(game::kItem, [&](rep::Entity& e) {
            Content c;
            if (read(e.state(game::item_state::kContent), e.id, c)) n += int(World::things_in(c.payload).count(s));
        });
        return n;
    }
    /// Every soul in it, in order.
    std::vector<Soul> inside(int machine, Soul bag) {
        std::vector<Soul> all;
        const Object* b = world(machine).find_soul(bag);
        if (!b) return all;
        std::vector<Thing> in;
        world(machine).stored_in(b->id, in);
        for (Thing t : in) all.push_back(world(machine).find(t)->soul);
        std::sort(all.begin(), all.end());
        return all;
    }
};

}  // namespace

// ---- changed, not built anew

/// A bag lies there, and its owner puts something in and takes something out. On the machines of the others only that comes and goes: the bag itself and all else in it stay the objects that they
/// were.
TEST(Changed_OnlyWhatHasComeOrGone) {
    for (int owner = 0; owner < 2; owner++) {
        Hall g;
        World& his = g.world(owner);
        const Soul bag = g.lying(owner, kBag), one = g.lying(owner, kJunk), two = g.lying(owner, kMagazine), three = g.lying(owner, kSight);
        const auto put = [&](Soul s) {
            REQUIRE(g.grab(owner, s));
            g.run(0.3);
            REQUIRE(his.put_in_bag(0, g.thing(owner, bag)));
            g.order("put in");
        };
        g.order("all of it lies there");
        put(one), put(two);
        std::map<int, Thing> bags, ones;
        for (int i = 0; i < 3; i++) bags[i] = g.world(i).find_soul(bag)->id, ones[i] = g.world(i).find_soul(one)->id;
        const auto built = [&](int i) { return g.world(i).builds; };
        const int before[3] = {built(0), built(1), built(2)};
        put(three);
        for (int i = 0; i < 3; i++) {
            if (i == owner) continue;
            CHECK_EQ(g.world(i).filled, 3);
            CHECK_EQ(built(i), before[i]);
        }
        // Out again with the one in the middle.
        REQUIRE(his.take_from_bag(0, g.thing(owner, bag), 1));
        g.order("one has come out");
        for (int i = 0; i < 3; i++) {
            CHECK_EQ(g.world(i).find_soul(bag)->id, bags[i]);
            CHECK_EQ(g.world(i).find_soul(one)->id, ones[i]);
            CHECK(g.inside(i, bag) == (std::vector<Soul>{one, three}));
            if (i != owner) CHECK_EQ(g.world(i).emptied, 1);
        }
    }
}

/// Whatever has been done to it: after each change it is what its owner has, and as many things have been made as have come.
TEST(Changed_AtRandom) {
    int changes = 0;
    for (u64 seed = 1; seed <= (kSlowBuild ? 2 : 12); seed++) {
        Hall g(2, {.seed = seed, .way = {.latency = 0.02, .jitter = 0.02, .loss = 0.05}});
        World& his = g.world(0);
        const Soul bag = g.lying(0, kBag);
        for (int i = 0; i < 3; i++) g.lying(0, u16(i == 0 ? kRound : i == 1 ? kMagazine : kJunk));
        g.order("all of it lies there");
        const int bags = g.world(1).builds;
        for (int i = 0; i < 60; i++, changes++) {
            const Thing b = g.thing(0, bag);
            if (g.random.chance(0.5) && !his.find(b)->stored.empty()) {
                if (his.take_one_from_bag(0, b, size_t(g.random.below(6)))) g.run(g.random.chance(0.3) ? 0.05 : 0.5);
                his.release(0);
            } else {
                std::vector<Thing> all;
                for (Thing t : his.in_reach())
                    if (his.find(t)->def != kBag && his.live(*his.find(t))) all.push_back(t);
                if (all.empty()) continue;
                const Thing t = all[size_t(g.random.below(int(all.size())))];
                his.grab(0, t);
                if (his.find(t)->def == kRound)
                    for (Thing other : all) his.scoop(0, other);
                g.run(g.random.chance(0.3) ? 0.05 : 0.5);
                if (!his.put_in_bag(0, b)) his.release(0);
            }
            if (i % 6 == 5) {
                g.order("after some changes");
                REQUIRE_MSG(g.world(1).state_of(g.thing(1, bag)) == his.state_of(b), "it is another one after %d changes", i);
            }
        }
        const Object* seen = g.world(1).find_soul(bag);
        REQUIRE(seen);
        CHECK_MSG(g.world(1).filled > 10, "only %d things", g.world(1).filled);
        CHECK_MSG(g.world(1).builds - bags < 200, "%d bags and other things built", g.world(1).builds - bags);
    }
    CHECK(changes > 100);
}

// ---- in his hand

/// From the first moment in which it is there, on every machine, and also as he puts something in or takes something out. The bag is the real one, and nobody sees it twice.
TEST(Open_TheySeeWhatIsInIt) {
    for (int who = 0; who < 3; who++) {
        Hall g;
        std::vector<Soul> in;
        const Soul bag = g.open_bag(who, {kGun, kMagazine, kJunk}, in);
        World& his = g.world(who);
        const auto all_see = [&](const std::vector<Soul>& what, const char* when) {
            for (int i = 0; i < 3; i++) {
                if (i == who) continue;
                const Object* b = g.real_bag(i, bag);
                REQUIRE_MSG(b != nullptr, "%s player %d sees only a picture", when, i);
                CHECK_MSG(b->open, "%s it is shut for player %d", when, i);
                CHECK_MSG(g.inside(i, bag) == what, "%s player %d sees something else in it", when, i);
                CHECK(!g.world(i).ghost_shown(g.entity(bag)));
                CHECK(!g.world(i).has_handle(g.entity(bag)));
            }
        };
        all_see(in, "in the beginning");
        const Object* mine = g.world((who + 1) % 3).find_soul(bag);
        const Thing the_bag = mine->id;
        REQUIRE(his.take_from_bag(0, g.thing(who, bag), 1));
        g.order("he takes the magazine out");
        all_see({in[0], in[2]}, "without the magazine");
        REQUIRE(his.put_in_bag(0, g.thing(who, bag)));
        g.order("he puts it back");
        all_see(in, "with it");
        CHECK_EQ(g.world((who + 1) % 3).find_soul(bag)->id, the_bag);
    }
}

/// It folds up before their eyes, and then it is a picture. When he opens it again the same one is there at once.
TEST(Open_ShutAndOpenedAgain) {
    for (const double shut_for : {0.05, 1.0, 6.0, 20.0}) {
        Hall g(2);
        std::vector<Soul> in;
        const Soul bag = g.open_bag(0, {kGun, kJunk}, in);
        const EntityId id = g.entity(bag);
        g.run(5);  // that it is open is a part of its content by now
        const Thing there = g.real_bag(1, bag)->id;
        const int filled = g.world(1).filled, builds = g.world(1).builds;
        REQUIRE(g.world(0).open_bag(1));
        REQUIRE(g.until(0.3, [&] { return g.world(1).folds(there); }));
        CHECK(g.real_bag(1, bag) && !g.world(1).ghost_shown(id));
        const double since = g.now;
        if (shut_for > 0.5) {
            REQUIRE(g.until(0.5, [&] { return g.world(1).ghost_shown(id); }));
            CHECK_MSG(g.now - since > 0.15, "it was gone after %.2f s", g.now - since);
            g.run(shut_for);
            CHECK(g.world(1).ghost_shown(id) && !g.real_bag(1, bag));
            CHECK(g.world(1).has_handle(id));
        } else {
            g.run(shut_for);
        }
        REQUIRE(g.world(0).open_bag(1));
        REQUIRE(g.until(0.15, [&] { return g.real_bag(1, bag) && g.real_bag(1, bag)->open && !g.world(1).ghost_shown(id); }));
        g.order("open again");
        CHECK_EQ(g.real_bag(1, bag)->id, there);
        CHECK(g.inside(1, bag) == in);
        CHECK_EQ(g.world(1).filled, filled);
        CHECK_EQ(g.world(1).builds, builds);
    }
}

/// He lets go of it, hangs it up, puts it on: for the others it is the same object, and in the air and on the floor it is solid again.
TEST(Open_HeLetsGoOfIt) {
    for (const bool hangs : {false, true}) {
        Hall g(3);
        std::vector<Soul> in;
        const Soul bag = g.open_bag(1, {kGun, kJunk}, in);
        const Thing there = g.real_bag(2, bag)->id;
        CHECK(g.real_bag(2, bag)->in_hand);
        if (hangs) REQUIRE(g.world(1).hang_up(1));
        g.run(0.2);
        CHECK_EQ(g.real_bag(2, bag)->shows_lock, hangs);
        g.world(1).release(1);
        g.order("he has let go of it");
        for (int i : {0, 2}) {
            const Object* b = g.real_bag(i, bag);
            REQUIRE(b != nullptr);
            CHECK(!b->in_hand && b->open && b->hangs == hangs);
            CHECK(g.inside(i, bag) == in);
        }
        CHECK_EQ(g.real_bag(2, bag)->id, there);
        REQUIRE(g.grab(1, bag, 1) && g.world(1).wear(1));
        g.order("on his back");
        CHECK_EQ(g.entity(bag), EntityId(0));
        for (int i : {0, 2}) CHECK(!g.world(i).find_soul(bag));
    }
}

/// What goes out of the bag is still seen in it until it is seen where it is now: it is never nowhere.
TEST(Open_NothingIsNowhereForAMoment) {
    Hall g(3);
    g.world(2).mischief.slowest_ghost = 8;
    std::vector<Soul> in;
    const Soul bag = g.open_bag(1, {kGun, kJunk}, in);
    REQUIRE(g.world(1).take_from_bag(0, g.thing(1, bag), 0));
    int nowhere = 0;
    for (int i = 0; i < 70; i++) {
        g.tick();
        const std::vector<Soul> lies = g.inside(2, bag);
        nowhere += std::find(lies.begin(), lies.end(), in[0]) == lies.end() && g.world(2).pictures(in[0]) == 0;
    }
    CHECK_EQ(nowhere, 0);
    g.order("it is in his hand");
}

/// Another one is asked for the bag itself by a hand at its grip, and has it.
TEST(Open_TheBagItself) {
    for (int who = 0; who < 3; who++) {
        Hall g(3);
        std::vector<Soul> in;
        const Soul bag = g.open_bag(who, {kGun, kJunk}, in);
        const int other = (who + 1) % 3;
        const int builds = g.world(other).builds;
        REQUIRE(g.grab(other, bag));
        g.order("somebody else has gripped it");
        CHECK(g.holds(other, bag) && !g.holds(who, bag));
        CHECK_EQ(int(g.owner(bag)), other);
        CHECK(g.inside(other, bag) == in);
        CHECK_EQ(g.world(other).builds, builds);
    }
}

/// No hand finds it from afar, nor when nobody may take anything from him: he is away.
TEST(Open_WhoCannotReachIt) {
    Hall g(2);
    std::vector<Soul> in;
    const Soul bag = g.open_bag(0, {kJunk}, in);
    CHECK(g.real_bag(1, bag)->reachable);
    g.world(1).away_.insert(0);
    g.run(0.1);
    CHECK(!g.real_bag(1, bag)->reachable);
    CHECK(!g.world(1).take_from_bag(0, g.thing(1, bag)));
    g.world(1).away_.clear();
    g.world(1).dead = true;
    g.run(0.1);
    CHECK(!g.real_bag(1, bag)->reachable);
    g.world(1).dead = false;
    g.run(0.1);
    CHECK(g.real_bag(1, bag)->reachable);
}

/// Nobody is struck by an open bag, and by a shut one as by any club.
TEST(Open_NobodyIsStruckByIt) {
    Hall g(2);
    std::vector<Soul> in;
    const Soul bag = g.open_bag(0, {kJunk}, in);
    CHECK(g.world(0).find_soul(bag)->passes);
    REQUIRE(g.world(0).open_bag(1));
    g.run(0.1);
    CHECK(!g.world(0).find_soul(bag)->passes);
    REQUIRE(g.world(0).open_bag(1));
    g.run(0.1);
    CHECK(g.world(0).find_soul(bag)->passes);
}

/// Who comes later sees it as well.
TEST(Open_SomebodyComesLater) {
    Hall g(3);
    REQUIRE(g.until(3.5, [&] { return g.at(2).say_goodbye(); }));
    g.at(2).leave();
    std::vector<Soul> in;
    const Soul bag = g.open_bag(1, {kGun, kJunk}, in);
    g.at(2).come_back();
    REQUIRE(g.until(20, [&] { return g.everybody_in(); }));
    g.order("he is there");
    REQUIRE(g.real_bag(2, bag) != nullptr);
    CHECK(g.inside(2, bag) == in && g.real_bag(2, bag)->open);
}

// ---- out of his hand

struct Who {
    int has, takes;
};
constexpr Who kWho[] = {{0, 1}, {1, 0}, {1, 2}};

/// It is in the other one's hand at once, as out of his own bag, and nothing is made for it. The bag of the first one has it no more, and everybody has heard so in the same moment.
TEST(Open_OutOfHisHand) {
    for (const auto [has, takes] : kWho)
        for (const double latency : {0.0025, 0.04, 0.12})
            for (int which = 0; which < 3; which++) {
                Hall g(3, {.way = {.latency = latency}});
                std::vector<Soul> in;
                const Soul bag = g.open_bag(has, {kGun, kMagazine, kJunk}, in);
                World& w = g.world(takes);
                const int builds = w.builds, filled = w.filled;
                REQUIRE(g.reach_for(takes, bag, in[size_t(which)]));
                const Thing his = w.find_soul(in[size_t(which)], true)->id;
                CHECK(g.holds(takes, in[size_t(which)]));
                int without = 0, sounds = int(w.out_of_holsters.size());
                for (int i = 0; i < 60; i++) {
                    g.tick();
                    without += !g.holds(takes, in[size_t(which)]);
                    // As long as he does not know that the other one has it, it stands nowhere on his own machine: in the bag it would lie there in full size.
                    Place told;
                    if (const rep::Entity* e = g.at(has).registry->find(g.entity(in[size_t(which)])); e && e->owner != has && read(e->state(game::item_state::kPlace), told) && told.who == has)
                        CHECK_MSG(g.world(has).pictures(in[size_t(which)]) == 0, "frame %d: it stands in his bag in full size", i);
                    // In the bag, or an item of its own: never both, never neither.
                    CHECK_MSG(int(g.told_in(bag, in[size_t(which)])) + g.told_beside(in[size_t(which)]) == 1, "frame %d: it is in the bag and beside it, or in neither", i);
                }
                CHECK_EQ(without, 0);
                CHECK_EQ(int(w.out_of_holsters.size()) - sounds, 1);
                g.order("he has it");
                CHECK_EQ(w.find_soul(in[size_t(which)], true)->id, his);
                CHECK_EQ(int(g.owner(in[size_t(which)])), takes);
                CHECK_EQ(int(g.owner(bag)), has);
                CHECK_EQ(w.builds, builds);
                CHECK_EQ(w.filled, filled);
                CHECK_EQ(g.there(in[size_t(which)]), 1);
                for (int i = 0; i < 3; i++) CHECK_EQ(g.inside(i, bag).size(), size_t(2));
            }
}

/// A gun with what is joined to it is one thing, and a handful of rounds is one question: with the trigger one of them, with the grip all.
TEST(Open_StacksAndGuns) {
    for (const auto [has, takes] : kWho)
        for (const bool one : {false, true})
            for (u64 seed = 1; seed < 5; seed++) {
                Hall g(3, {.seed = seed});
                World &his = g.world(has), &w = g.world(takes);
                const Soul bag = g.lying(has, kBag), gun = g.lying(has, kGun), magazine = g.lying(has, kMagazine);
                std::vector<Soul> rounds;
                for (int i = 0; i < 3; i++) rounds.push_back(g.lying(has, kRound));
                g.order("all of it lies there");
                REQUIRE(g.grab(has, magazine));
                g.run(0.5);
                REQUIRE(g.until(1, [&] { return his.join(0, g.thing(has, gun)); }));
                his.release(0);
                g.run(0.5);
                REQUIRE(g.grab(has, gun));
                g.run(0.3);
                REQUIRE(his.put_in_bag(0, g.thing(has, bag)));
                g.run(0.3);
                REQUIRE(g.grab(has, rounds[0]) && his.scoop(0, g.thing(has, rounds[1])) && his.scoop(0, g.thing(has, rounds[2])));
                g.run(0.3);
                REQUIRE(his.put_in_bag(0, g.thing(has, bag)));
                REQUIRE(g.grab(has, bag, 1) && his.open_bag(1));
                g.order("he holds it open");
                REQUIRE(g.reach_for(takes, bag, gun, 0) && g.reach_for(takes, bag, rounds[0], 1, one));
                g.order("the gun and the rounds");
                CHECK(g.holds(takes, gun) && g.holds(takes, magazine));
                CHECK_EQ(w.in_hand(1).size(), size_t(one ? 1 : 3));
                for (int i = 0; i < 3; i++) CHECK_EQ(g.inside(i, bag).size(), size_t(one ? 2 : 0));
                for (Soul s : {gun, magazine, rounds[0], rounds[1], rounds[2]}) CHECK_EQ(g.there(s), 1);
            }
}

/// For the same thing the hand of him who has the bag comes first, by his own machine; and of two others the one who is heard first. Nobody has it twice, and it is never gone.
TEST(Open_BothReachForIt) {
    int won[2] = {};
    for (const auto [has, takes] : kWho)
        for (int apart = -12; apart <= 12; apart += 2) {
            Hall g(3);
            std::vector<Soul> in;
            const Soul bag = g.open_bag(has, {kJunk, kMagazine}, in);
            const auto he = [&] { g.reach_for(has, bag, in[0]); };
            const auto other = [&] { g.reach_for(takes, bag, in[0]); };
            apart < 0 ? he() : other();
            for (int i = 0; i < std::abs(apart); i++) g.tick();
            apart < 0 ? other() : he();
            g.order("both have reached for it");
            CHECK_EQ(int(g.holds(has, in[0])) + int(g.holds(takes, in[0])), 1);
            CHECK_EQ(g.there(in[0]), 1);
            won[g.holds(takes, in[0])]++;
        }
    CHECK_MSG(won[0] > 8 && won[1] > 8, "the owner %d times, the other %d times", won[0], won[1]);
}

TEST(Open_TwoOthersReachForIt) {
    int won[3] = {};
    for (int has = 0; has < 3; has++)
        for (int apart = -9; apart <= 9; apart += 3) {
            const int a = (has + 1) % 3, b = (has + 2) % 3;
            Hall g(3);
            std::vector<Soul> in;
            const Soul bag = g.open_bag(has, {kJunk, kMagazine}, in);
            g.reach_for(apart < 0 ? a : b, bag, in[0]);
            for (int i = 0; i < std::abs(apart); i++) g.tick();
            g.reach_for(apart < 0 ? b : a, bag, in[0]);
            // And another thing in the same moment: that has nothing to do with it.
            g.reach_for(a, bag, in[1], 1);
            g.order("both have reached for it");
            CHECK_EQ(int(g.holds(a, in[0])) + int(g.holds(b, in[0])), 1);
            CHECK(g.holds(a, in[1]));
            CHECK_EQ(g.there(in[0]), 1);
            won[g.holds(a, in[0]) ? a : b]++;
        }
    CHECK(won[0] > 2 && won[1] > 2 && won[2] > 2);
}

/// Whatever he does with the bag in the moment in which somebody grips something in it: that is there once afterwards, and has the one who took it when he had seen it open.
void in_the_same_moment(const char* what, const std::function<void(Hall&, int has, Soul bag)>& deed, int gets_at_least) {
    int got = 0, played = 0;
    for (const auto [has, takes] : kWho)
        for (int apart = -15; apart <= 15; apart += kSlowBuild ? 10 : 3) {
            Hall g(3, {.seed = u64(100 + apart)});
            std::vector<Soul> in;
            const Soul bag = g.open_bag(has, {kJunk, kMagazine}, in);
            if (apart < 0) {
                deed(g, has, bag);
                for (int i = 0; i < -apart; i++) g.tick();
                g.reach_for(takes, bag, in[0]);
            } else {
                if (!g.reach_for(takes, bag, in[0])) continue;
                for (int i = 0; i < apart; i++) g.tick();
                deed(g, has, bag);
            }
            played++;
            g.order(what);
            CHECK_MSG(g.there(in[0]) == 1 && g.there(in[1]) == 1, "%s, %d frames: it is there %d times", what, apart, g.there(in[0]));
            got += g.holds(takes, in[0]);
        }
    std::printf("    %s: he has it %d times of %d\n", what, got, played);
    CHECK_MSG(got >= (kSlowBuild ? 0 : gets_at_least), "%s: he has it %d times of %d", what, got, played);
}
TEST(Open_HeShutsIt) {
    in_the_same_moment("he shuts it", [](Hall& g, int has, Soul) { REQUIRE(g.world(has).open_bag(1)); }, 17);
}
TEST(Open_HePutsItOn) {
    in_the_same_moment("he puts it on", [](Hall& g, int has, Soul) { REQUIRE(g.world(has).wear(1)); }, 9);
}
TEST(Open_HeThrowsIt) {
    in_the_same_moment("he throws it", [](Hall& g, int has, Soul) { g.world(has).release(1, true); }, 33);
}
TEST(Open_HeHangsItUp) {
    in_the_same_moment("he hangs it up", [](Hall& g, int has, Soul) { g.world(has).hang_up(1); g.world(has).release(1); }, 33);
}
TEST(Open_HeDies) {
    in_the_same_moment("he dies", [](Hall& g, int has, Soul) { g.world(has).release(1), g.world(has).release(0); }, 33);
}
TEST(Open_SomebodyElseGetsTheBag) {
    in_the_same_moment("he gives it away", [](Hall& g, int has, Soul bag) { g.grab((has + 1) % 3, bag, 1); }, 26);
}

/// The way that a bag takes which is a pouch: it goes into a holster in that moment.
TEST(Open_APouchGoesIntoItsHolster) {
    int got = 0;
    for (int apart = -9; apart <= 12; apart += 3) {
        Hall g(3);
        for (int m = 0; m < 3; m++) g.world(m).pouches = true;
        std::vector<Soul> in;
        const Soul bag = g.open_bag(1, {kJunk}, in);
        if (apart < 0) {
            REQUIRE(g.world(1).store(1, 0));
            for (int i = 0; i < -apart; i++) g.tick();
            g.reach_for(2, bag, in[0]);
        } else {
            REQUIRE(g.reach_for(2, bag, in[0]));
            for (int i = 0; i < apart; i++) g.tick();
            REQUIRE(g.world(1).store(1, 0));
        }
        g.order("it is in his holster");
        CHECK_EQ(g.there(in[0]), 1);
        got += g.holds(2, in[0]);
    }
    CHECK_MSG(got >= 2 && got <= 6, "%d", got);
}

/// What he does with it before he has heard that it is his counts as soon as it is, and has never been if it is not.
TEST(Open_HeUsesItBeforeTheAnswer) {
    for (const auto [has, takes] : kWho)
        for (int deed = 0; deed < 7; deed++)
            for (const bool refused : {false, true}) {
                Hall g(3, {.way = {.latency = 0.08}});
                std::vector<Soul> in;
                World& w = g.world(takes);
                const Soul own = g.lying(takes, deed == 1 ? kGun : kBag);
                Object& gun = *g.world(has).find(g.make(has, kGun));
                const Soul the_gun = gun.soul;
                while (gun.rounds.size() < 3) gun.rounds.push_back(g.ledger.create("round in it"));
                const std::vector<Soul> rounds = gun.rounds;
                const Soul bag = g.open_bag(has, {kMagazine, kRound}, in);
                REQUIRE(g.grab(has, the_gun) && g.world(has).put_in_bag(0, g.thing(has, bag)));
                g.order("a gun is in it as well");
                if (deed < 2) REQUIRE(g.grab(takes, own, 1));
                g.run(0.5);
                const Soul what = deed == 1 ? in[1] : the_gun;
                if (refused) REQUIRE(g.reach_for(has, bag, what));
                REQUIRE(g.reach_for(takes, bag, what));
                g.tick();
                std::vector<Soul> out;  // of the gun
                switch (deed) {
                    case 0: w.put_in_bag(0, g.thing(takes, own)); break;
                    case 1: w.load(0, g.thing(takes, own)); break;
                    case 2: w.store(0, 0); break;
                    case 3: w.release(0); break;
                    case 4: w.release(0, true); break;
                    case 5:
                        if (w.fire(0)) out.push_back(rounds.back());
                        break;
                    case 6:
                        w.eject(0);
                        break;
                }
                g.order("he has done something with it");
                CHECK_MSG(g.there(what) == 1, "deed %d, refused %d: it is there %d times", deed, refused, g.there(what));
                for (Soul s : rounds)
                    if (refused || std::find(out.begin(), out.end(), s) == out.end()) CHECK_MSG(g.there(s) == 1, "deed %d, refused %d: round %u is there %d times", deed, refused, s, g.there(s));
            }
}

/// The other one has it already. He pulls a round out of it in each of the frames in which he can still think that it is his, also in the one in which it goes back.
TEST(Open_HeEmptiesItAsItGoesBack) {
    int got = 0, late = 0;
    for (const auto [has, takes] : kWho)
        for (int frame = 0; frame < 30; frame++) {
            Hall g(3, {.way = {.latency = 0.04}});
            std::vector<Soul> in;
            Object& gun = *g.world(has).find(g.make(has, kGun));
            const Soul the_gun = gun.soul;
            while (gun.rounds.size() < 3) gun.rounds.push_back(g.ledger.create("round in it"));
            const std::vector<Soul> rounds = gun.rounds;
            const Soul bag = g.open_bag(has, {kMagazine}, in);
            REQUIRE(g.grab(has, the_gun) && g.world(has).put_in_bag(0, g.thing(has, bag)));
            g.order("a gun is in it as well");
            g.run(0.5);
            REQUIRE(g.reach_for(has, bag, the_gun));
            REQUIRE(g.reach_for(takes, bag, the_gun));
            for (int i = 0; i < frame; i++) g.tick();
            (g.world(takes).eject(0) ? got : late)++;
            g.order("it is not his");
            CHECK_MSG(g.there(the_gun) == 1, "%d frames later: it is there %d times", frame, g.there(the_gun));
            for (Soul s : rounds) CHECK_MSG(g.there(s) == 1, "%d frames later: round %u is there %d times", frame, s, g.there(s));
        }
    CHECK(got > 10 && late > 10);
}

/// One of the two is cut off for a while: after three seconds the hand opens, and a question that is older than a second takes nothing out of a bag any more.
TEST(Open_NobodyHearsHim) {
    int late = 0;
    for (const auto [has, takes] : {Who{0, 1}, Who{1, 0}, Who{1, 2}})
        for (const double silent : {0.5, 2.0, 5.0, 12.0})
            for (int before = -2; before <= 8; before += 5) {
                Hall g(3);
                std::vector<Soul> in;
                const Soul bag = g.open_bag(has, {kJunk, kMagazine}, in);
                const int cut = has == 0 ? takes : has;
                if (before < 0) {
                    g.outage(cut, silent);
                    for (int i = 0; i < -before; i++) g.tick();
                }
                REQUIRE(g.reach_for(takes, bag, in[0]));
                if (before >= 0) {
                    for (int i = 0; i < before; i++) g.tick();
                    g.outage(cut, silent);
                }
                g.run(silent + 0.5);
                if (silent > 4 && before < 0) {
                    CHECK_MSG(!g.holds(takes, in[0]), "after %.1f s", silent);
                    late++;
                }
                g.order("all can be heard again");
                CHECK_MSG(g.there(in[0]) == 1, "%.1f s, %d: it is there %d times", silent, before, g.there(in[0]));
                if (silent > 4 && before < 0) CHECK(g.inside(has, bag).size() == 2);
            }
    CHECK(late > 4);
}

/// His one hand has asked for the bag itself, the other one takes something out, in both orders, and there is something new in it.
TEST(Open_TheBagIsHisBeforeTheThing) {
    for (const auto [has, takes] : kWho)
        for (int apart = -8; apart <= 8; apart += 2)
            for (const bool news : {false, true}) {
                Hall g(3, {.way = {.latency = 0.06}});
                std::vector<Soul> in;
                const Soul bag = g.open_bag(has, {kJunk, kMagazine}, in), other = g.lying(has, kSight);
                g.order("something lies beside it");
                REQUIRE(g.grab(has, other));
                g.run(0.3);
                if (news) REQUIRE(g.world(has).put_in_bag(0, g.thing(has, bag)));
                if (apart < 0) {
                    REQUIRE(g.grab(takes, bag, 1));
                    for (int i = 0; i < -apart; i++) g.tick();
                    g.reach_for(takes, bag, in[0]);
                } else {
                    REQUIRE(g.reach_for(takes, bag, in[0]));
                    for (int i = 0; i < apart; i++) g.tick();
                    g.grab(takes, bag, 1);
                }
                g.order("the bag and what was in it");
                for (Soul s : {bag, in[0], in[1], other}) CHECK_EQ(g.there(s), 1);
                CHECK_MSG(g.holds(takes, in[0]) || g.inside(takes, bag).size() > (news ? 2u : 1u), "it is with nobody, %d", apart);
            }
}

/// Another number lies there by now, so not what he has in his hand.
TEST(Open_AnotherNumberLiesThere) {
    for (const bool more : {false, true}) {
        Hall g(2, {.way = {.latency = 0.1}});
        World& his = g.world(0);
        const Soul bag = g.lying(0, kBag);
        std::vector<Soul> rounds;
        for (int i = 0; i < 4; i++) rounds.push_back(g.lying(0, kRound));
        g.order("all of it lies there");
        REQUIRE(g.grab(0, rounds[0]) && his.scoop(0, g.thing(0, rounds[1])) && his.scoop(0, g.thing(0, rounds[2])));
        g.run(0.3);
        REQUIRE(his.put_in_bag(0, g.thing(0, bag)) && g.grab(0, bag, 1) && his.open_bag(1));
        g.order("three rounds in it");
        if (!more) {
            REQUIRE(his.take_one_from_bag(0, g.thing(0, bag)));
        }
        REQUIRE(g.reach_for(1, bag, his.find_soul(bag)->stored.empty() ? rounds[1] : his.find(his.find_soul(bag)->stored[0])->soul));
        const size_t had = g.world(1).in_hand(0).size();
        g.order("he has reached for all of them");
        for (Soul s : rounds) CHECK_EQ(g.there(s), 1);
        CHECK_EQ(g.world(1).in_hand(0).size(), more ? had : size_t(0));
    }
}

/// What is locked to him is seen by everybody, and nobody reaches into it, also not with a question that was made up.
TEST(Open_ALockedPouch) {
    Hall g(3);
    for (int m = 0; m < 3; m++) g.world(m).pouches = true;
    std::vector<Soul> in;
    const Soul bag = g.open_bag(1, {kJunk}, in);
    REQUIRE(g.world(1).store(1, 0) && g.world(1).lock(0));
    g.order("locked to his holster");
    REQUIRE(g.world(1).draw(1, 0) && g.world(1).open_bag(1));
    g.order("open in his hand");
    for (int i : {0, 2}) {
        CHECK(g.inside(i, bag) == in && !g.real_bag(i, bag)->reachable);
        CHECK(!g.reach_for(i, bag, in[0]));
        std::vector<u8> bytes;
        write(bytes, OutArgs{7, 0, {0, u8(g.world(i).find(g.real_bag(i, bag)->stored[0])->cell), 0, kJunk, 1, false}});
        g.at(i).registry->send_event(g.entity(bag), game::kOutOfBag, bytes, rep::Audience::owner(), rep::Delivery::Ordered);
    }
    g.order("both have asked for it");
    CHECK(g.inside(1, bag) == in);
}

/// It is shut and has been so for a while: whatever is asked for, nothing comes out of it. Shut a moment ago somebody can still have seen it open.
TEST(Open_AQuestionAboutAShutBag) {
    for (const double ago : {0.1, 1.5}) {
        Hall g(2, {.way = {.latency = 0.01}});
        std::vector<Soul> in;
        const Soul bag = g.open_bag(0, {kJunk, kMagazine}, in);
        REQUIRE(g.reach_for(1, bag, in[0]));
        g.order("he has taken something out");
        const int cell = g.world(1).find(g.real_bag(1, bag)->stored[0])->cell;
        REQUIRE(g.world(0).open_bag(1));
        g.run(ago);
        std::vector<u8> bytes;
        write(bytes, OutArgs{9, 1, {0, u8(cell), 0, kMagazine, 1, false}});
        g.at(1).registry->send_event(g.entity(bag), game::kOutOfBag, bytes, rep::Audience::owner(), rep::Delivery::Ordered);
        g.order("he has asked for the rest");
        CHECK_EQ(g.inside(0, bag).size(), size_t(ago < 0.5 ? 0 : 1));
        CHECK_EQ(g.there(in[1]), 1);
    }
}

/// The host goes on, the session ends, somebody goes or is lost, or the items are switched off while a question is under way: whatever comes of it, nothing is twice there and nothing is gone.
TEST(Open_ItEndsMeanwhile) {
    for (const auto [has, takes] : kWho)
        for (int how = 0; how < 6; how++)
            for (int frames = 0; frames < 14; frames += kSlowBuild ? 6 : 2) {
                // In a level everything of somebody who is lost stays with the host, and he has it too.
                Hall g(3, {.seed = u64(1 + frames), .hub = how == 3 || how == 4});
                std::vector<Soul> in;
                const Soul bag = g.open_bag(has, {kJunk, kMagazine, kSight}, in);
                REQUIRE(g.reach_for(takes, bag, in[0]));
                for (int i = 0; i < frames; i++) g.tick();
                switch (how) {
                    case 0:
                        g.change_scene();
                        REQUIRE(g.until(20, [&] { return g.everybody_in(); }));
                        break;
                    case 1: {
                        if (!has) continue;
                        const bool gone = g.until(3, [&] { return g.at(has).say_goodbye(); });
                        REQUIRE(gone);
                        g.at(has).leave();
                        break;
                    }
                    case 2: {
                        if (!takes) continue;
                        REQUIRE(g.until(6, [&] { return g.at(takes).say_goodbye(); }));
                        g.at(takes).leave();
                        break;
                    }
                    case 3:
                        if (!takes) continue;
                        g.lose_one_and_look(takes);
                        REQUIRE_MSG(g.ok(), "%d has it, %d takes it and is lost after %d frames:%s", has, takes, frames, g.report().c_str());
                        continue;
                    case 4:
                        if (!has) continue;
                        g.lose_one_and_look(has);
                        REQUIRE_MSG(g.ok(), "%d has it and is lost, %d takes it, %d frames:%s", has, takes, frames, g.report().c_str());
                        continue;
                    case 5:
                        g.at(takes).switch_off();
                        g.run(1);
                        g.at(takes).switch_on();
                        break;
                }
                g.settle();
                REQUIRE_MSG(g.ok(), "%d has it, %d takes it, end %d after %d frames:%s", has, takes, how, frames, g.report().c_str());
                // One of them had it on him when the host went on.
                if (how == 0) CHECK_MSG(g.there(in[0]) == 1, "%d has it, %d takes it, the host goes on after %d frames: it is there %d times", has, takes, frames, g.there(in[0]));
            }
}

/// And when the host closes the game in that moment.
TEST(Open_TheHostClosesTheGame) {
    for (const bool hub : {false, true})
        for (const auto [has, takes] : kWho)
            for (int frames = 0; frames < 14; frames += 2) {
                Hall g(3, {.seed = u64(1 + frames), .hub = hub});
                std::vector<Soul> in;
                const Soul bag = g.open_bag(has, {kJunk, kMagazine, kSight}, in);
                REQUIRE(g.reach_for(takes, bag, in[0]));
                for (int i = 0; i < frames; i++) g.tick();
                g.close_the_game();
                g.run(3);
                g.check_what_is_left();
                REQUIRE_MSG(g.ok(), "%d has it, %d takes it, %d frames:%s", has, takes, frames, g.report().c_str());
            }
}

// ---- into it

/// What somebody puts into the bag in his hand goes where he has let go of it, and is his whose bag it is. On the machine of him who has put it there it stays the thing that he had in his hand.
TEST(Open_IntoHisHand) {
    for (const auto [has, puts] : kWho)
        for (const double latency : {0.0025, 0.04, 0.12})
            for (const u16 def : {u16(kJunk), u16(kGun), u16(kRound)}) {
                Hall g(3, {.way = {.latency = latency}});
                std::vector<Soul> in;
                const Soul what = g.lying(puts, def), more = g.lying(puts, kRound), third = g.lying(puts, kRound);
                const Soul bag = g.open_bag(has, {kMagazine, kJunk}, in);
                World& w = g.world(puts);
                REQUIRE(g.grab(puts, what));
                const bool handful = def == kRound;
                if (handful) REQUIRE(w.scoop(0, g.thing(puts, more)) && w.scoop(0, g.thing(puts, third)));
                g.run(0.5);
                const Thing his = w.find_soul(what, true)->id;
                const int builds = w.builds, filled = w.filled;
                REQUIRE(w.put_in_bag(0, g.thing(puts, bag)));
                for (int i = 0; i < 50; i++) {
                    g.tick();
                    const std::vector<Soul> lies = g.inside(puts, bag);
                    CHECK_MSG((handful || w.find(his)) && std::find(lies.begin(), lies.end(), what) != lies.end(), "frame %d: it is not in the bag any more", i);
                    CHECK_MSG(int(g.told_in(bag, what)) + g.told_beside(what) == 1, "frame %d: it is in the bag and beside it, or in neither", i);
                }
                g.order("it is in his bag");
                for (int i = 0; i < 3; i++) CHECK_EQ(g.inside(i, bag).size(), size_t(handful ? 5 : 3));
                CHECK_EQ(g.entity(what), EntityId(0));
                CHECK_EQ(int(g.owner(bag)), has);
                CHECK_EQ(w.builds, builds);
                // A handful is a stack in there, and which of them leads it is chance: then it is made once more.
                if (!handful) CHECK_EQ(w.filled, filled);
                CHECK_EQ(g.there(what), 1);
            }
}

/// Onto shells that lie in there already, one after the other, and before he has heard of the one before: each of them is there once, and those that were in there stay the owner's.
TEST(Open_OntoAStackInHisBag) {
    for (const auto [has, puts] : kWho)
        for (const int wait : {1, 4, 9, 60}) {
            Hall g(3, {.way = {.latency = 0.05}, .mischief = {.stacks = 1}});
            std::vector<Soul> in, more;
            for (int i = 0; i < 3; i++) more.push_back(g.lying(puts, kRound));
            const Soul bag = g.open_bag(has, {kRound, kJunk}, in);
            for (Soul s : more) {
                REQUIRE(g.grab(puts, s));
                for (int i = 0; i < 12; i++) g.tick();
                REQUIRE(g.world(puts).put_in_bag(0, g.thing(puts, bag)));
                for (int i = 0; i < wait; i++) g.tick();
            }
            g.order("a stack of four");
            for (int i = 0; i < 3; i++) CHECK_EQ(g.inside(i, bag).size(), size_t(5));
            for (Soul s : more) CHECK_EQ(g.there(s), 1);
            for (Soul s : in) CHECK_EQ(g.there(s), 1);
        }
}

/// He shuts it, fills it, puts it on, lets go of it, gives it away or dies in that moment: then it lies before the bag, or is in it. Nobody has lost it.
TEST(Open_IntoItInTheSameMoment) {
    int in_it = 0, beside = 0;
    for (const auto [has, puts] : kWho)
        for (int deed = 0; deed < 8; deed++)
            for (int apart = -12; apart <= 12; apart += kSlowBuild ? 12 : 4) {
                Hall g(3, {.seed = u64(50 + apart)});
                std::vector<Soul> in, more;
                const Soul what = g.lying(puts, kGun);
                for (int i = 0; i < 4; i++) more.push_back(g.lying(has, kSight));
                const Soul bag = g.open_bag(has, {kMagazine, kJunk}, in);
                REQUIRE(g.grab(puts, what));
                g.run(0.5);
                World& his = g.world(has);
                const auto does = [&] {
                    switch (deed) {
                        case 0: his.open_bag(1); break;
                        case 1:  // it is full now
                            for (Soul s : more) g.grab(has, s), his.put_in_bag(0, g.thing(has, bag));
                            break;
                        case 2: his.wear(1); break;
                        case 3: his.release(1, true); break;
                        case 4: his.hang_up(1), his.release(1); break;
                        case 5: g.grab((has + 1) % 3 == puts ? (has + 2) % 3 : (has + 1) % 3, bag, 1); break;
                        case 6: g.reach_for(has, bag, in[1]); break;
                        case 7: g.grab(puts, bag, 1); break;  // he wants the bag himself
                    }
                };
                const auto puts_in = [&] { g.world(puts).put_in_bag(0, g.thing(puts, bag)); };
                apart < 0 ? does() : puts_in();
                for (int i = 0; i < std::abs(apart); i++) g.tick();
                apart < 0 ? puts_in() : does();
                g.world(puts).release(0);
                g.order("he has put it in, and the other one has done something");
                for (Soul s : {what, in[0], in[1], bag}) CHECK_MSG(g.there(s) == 1, "deed %d, %d frames: #%u is there %d times", deed, apart, s, g.there(s));
                (g.entity(what) ? beside : in_it)++;
            }
    CHECK_MSG(in_it > 30 && beside > (kSlowBuild ? 6 : 15), "%d times in it, %d times beside it", in_it, beside);
}

/// He has seen it open and let go of something over it. By the time his friend hears of that he has shut it, thrown it, hung it up, let go of it, put it on or given it away: it is in there all the same, once. Alone it
/// would be.
TEST(Open_WhateverHeDoesWithItMeanwhile) {
    static const char* const names[] = {"hangs it up", "throws it", "gives it away", "puts it on", "shuts it", "lets go of it", "puts it into his stash"};
    for (const auto [has, puts] : kWho)
        for (int deed = 0; deed < 7; deed++) {
            int played = 0;
            for (const double latency : {0.02, 0.06})
                for (int apart = -9; apart <= 9; apart += kSlowBuild ? 6 : 2) {
                    Hall g(3, {.way = {.latency = latency}, .hub = deed == 6});
                    std::vector<Soul> in;
                    const Soul what = g.lying(puts, kGun);
                    const Soul bag = g.open_bag(has, {kMagazine, kJunk}, in);
                    REQUIRE(g.grab(puts, what));
                    g.run(0.5);
                    World& his = g.world(has);
                    const auto does = [&] {
                        switch (deed) {
                            case 0: his.hang_up(1), his.release(1); break;
                            case 1: his.release(1, true); break;
                            case 2: g.grab(3 - has - puts, bag, 1); break;
                            case 3: his.wear(1); break;
                            case 4: his.open_bag(1); break;
                            case 5: his.release(1); break;
                            case 6: his.put_in_stash(1); break;
                        }
                    };
                    if (apart < 0) does();
                    for (int i = apart; i < 0; i++) g.tick();
                    const Object* seen = g.world(puts).find_soul(bag);
                    if (!seen || !seen->open || seen->stand == Object::Stand::Parked || !g.world(puts).put_in_bag(0, g.thing(puts, bag))) continue;
                    CHECK(g.world(puts).into_his_bags.empty());
                    for (int i = 0; i < apart; i++) g.tick();
                    if (apart >= 0) does();
                    g.world(puts).release(0);
                    g.order(names[deed]);
                    played++;
                    CHECK_MSG(g.there(what) == 1, "he %s, %d frames: it is there %d times", names[deed], apart, g.there(what));
                    CHECK_MSG(g.entity(what) == 0, "%d has it, %d puts it in, %.0f ms: he %s, %d frames apart, and it lies on the floor", has, puts, latency * 1000, names[deed], apart);
                    CHECK_EQ(g.world(puts).into_his_bags.size(), size_t(1));
                }
            CHECK_MSG(played >= (kSlowBuild ? 4 : 9), "he %s: only %d times", names[deed], played);
        }
}

/// The bag goes from hand to hand, and before the new one has said that he has it somebody takes something out of it, or puts something in.
TEST(Open_OnItsWayFromHandToHand) {
    int got = 0, played = 0;
    for (const auto [has, he] : kWho)
        for (const bool in_it : {false, true})
            for (int frames = 1; frames < 16; frames += kSlowBuild ? 5 : 2) {
                Hall g(3, {.seed = u64(frames)});
                const int third = 3 - has - he;
                std::vector<Soul> in;
                const Soul mine = g.lying(he, kGun);
                const Soul bag = g.open_bag(has, {kMagazine, kJunk}, in);
                if (in_it) REQUIRE(g.grab(he, mine));
                g.run(0.5);
                g.grab(third, bag, 1);
                REQUIRE(g.until(2, [&] { return g.at(he).registry->find(g.entity(bag))->owner == third; }));
                for (int i = 1; i < frames; i++) g.tick();
                const Object* seen = g.world(he).find_soul(bag);
                if (!seen || !seen->open || seen->stand == Object::Stand::Parked) continue;
                if (in_it ? !g.world(he).put_in_bag(0, g.thing(he, bag)) : !g.reach_for(he, bag, in[0])) continue;
                g.order("while it goes from hand to hand");
                played++;
                for (Soul s : {mine, in[0], in[1], bag}) CHECK_MSG(g.there(s) == 1, "%d frames: #%u is there %d times", frames, s, g.there(s));
                got += in_it ? g.entity(mine) == 0 : g.holds(he, in[0]);
            }
    CHECK_MSG(played >= (kSlowBuild ? 6 : 30) && got == played, "%d of %d times it is where he wanted it", got, played);
}

/// The same when the friend's machine has never seen that thing, and needs a second or two to make it: what counts is how the bag was when it was put in.
TEST(Open_ItHasToBeMadeFirst) {
    static const char* const names[] = {"shuts it", "puts it on", "hangs it up", "gives it away", "puts it on and takes it off again", "ends the level"};
    for (const auto [has, puts] : kWho)
        for (int deed = 0; deed < 6; deed++)
            for (const int apart : {12, 40})
                for (u64 seed = 1; seed < 5; seed++) {
                    Hall g(3, {.seed = seed});
                    std::vector<Soul> in;
                    const Soul what = g.lying(puts, kGun);
                    const Soul bag = g.open_bag(has, {kMagazine, kJunk}, in);
                    // Out of his stash: nobody else has ever seen it.
                    REQUIRE(g.grab(puts, what) && g.world(puts).put_in_stash(0));
                    g.run(5);
                    const std::vector<Thing> stash = g.world(puts).stash();
                    size_t which = 0;
                    while (g.world(puts).find(stash[which])->soul != what) which++;
                    REQUIRE(g.world(puts).take_from_stash(0, which));
                    g.run(1);
                    World& his = g.world(has);
                    his.mischief.slowest_build = 140;
                    REQUIRE(g.world(puts).put_in_bag(0, g.thing(puts, bag)));
                    for (int i = 0; i < apart; i++) g.tick();
                    switch (deed) {
                        case 0: REQUIRE(his.open_bag(1)); break;
                        case 1: REQUIRE(his.wear(1)); break;
                        case 2: his.hang_up(1), his.release(1); break;
                        case 3: g.grab(3 - has - puts, bag, 1); break;
                        case 4:
                            REQUIRE(his.wear(1));
                            for (int i = 0; i < 6; i++) g.tick();
                            REQUIRE(his.take_off(1, kBag));
                            break;
                        case 5: g.change_scene(); REQUIRE(g.until(20, [&] { return g.everybody_in(); })); break;
                    }
                    if (deed == 5) g.settle();
                    else g.order(names[deed]);
                    CHECK_MSG(g.there(what) == 1, "%d has it, %d puts it in, he %s after %d frames: it is there %d times", has, puts, names[deed], apart, g.there(what));
                    CHECK_MSG(g.entity(what) == 0, "%d has it, %d puts it in, he %s after %d frames: it lies on the floor", has, puts, names[deed], apart);
                }
}

/// His network stood still for a second, and he has gone on seeing it open. In truth it was shut all that time: it lies before the bag when his word arrives.
TEST(Open_IntoItLongAfterItWasShut) {
    for (const auto [has, puts] : kWho) {
        Hall g(3);
        std::vector<Soul> in;
        const Soul what = g.lying(puts, kGun);
        const Soul bag = g.open_bag(has, {kMagazine, kJunk}, in);
        REQUIRE(g.grab(puts, what));
        g.run(0.5);
        g.outage(puts ? puts : has, 1.2);
        REQUIRE(g.world(has).open_bag(1));
        g.run(0.4);
        REQUIRE(g.world(puts).put_in_bag(0, g.thing(puts, bag)));
        g.order("all can be heard again");
        CHECK_EQ(g.there(what), 1);
        CHECK(g.entity(what) != 0);
        for (int i = 0; i < 3; i++) CHECK(!g.told_in(bag, what));
        CHECK_EQ(g.inside(has, bag).size(), size_t(2));
    }
}

/// The host or a guest presses a clear button while somebody holds a bag open. What is in that is his, and nothing of it goes, on no machine and for no frame. Out of a bag that lies there it goes, as alone.
TEST(Open_TheClearButtons) {
    for (int has = 0; has < 3; has++)
        for (int presses = 0; presses < 2; presses++)
            for (const Clear what : {Clear::AllMagazines, Clear::Weapons, Clear::Everything}) {
                Hall g(3);
                std::vector<Soul> in;
                const Soul bag = g.open_bag(has, {kMagazine, kGun, kJunk}, in);
                int filled[3];
                for (int i = 0; i < 3; i++) filled[i] = g.world(i).filled + g.world(i).emptied;
                g.at(presses).core->clear(what);
                for (int f = 0; f < 60; f++) {
                    g.tick();
                    for (int i = 0; i < 3; i++) CHECK_MSG(g.inside(i, bag).size() == 3, "%d has it, %d presses, frame %d: %d sees %zu things in it", has, presses, f, i, g.inside(i, bag).size());
                }
                g.order("it is all there");
                for (int i = 0; i < 3; i++) CHECK_EQ(g.world(i).filled + g.world(i).emptied, filled[i]);
                for (Soul s : in) CHECK_EQ(g.there(s), 1);
                if (what == Clear::Everything) continue;
                g.world(has).release(1);
                g.order("it lies there");
                g.at(presses).core->clear(what);
                g.order("and is cleared");
                for (int i = 0; i < 3; i++) CHECK_MSG(g.inside(i, bag).size() == 2, "%d has it, %d presses: %d sees %zu things in it when it lies there", has, presses, i, g.inside(i, bag).size());
            }
}

/// Two shells out of one holster, one in each hand, and one of them goes into the bag, or each into a cell of its own. For the others they count as one until it is said that they are two: none goes along with the other.
TEST(Open_TwoShellsOutOfAHolster) {
    for (const auto [has, puts] : kWho)
        for (const bool both : {false, true})
            for (int frames = 0; frames < 14; frames += 2) {
                Hall g(3, {.seed = u64(1 + frames)});
                std::vector<Soul> in;
                const Soul a = g.lying(puts, kRound), b = g.lying(puts, kRound);
                const Soul bag = g.open_bag(has, {kJunk}, in);
                World& w = g.world(puts);
                REQUIRE(g.grab(puts, a) && w.scoop(0, g.thing(puts, b)));
                g.run(0.4);
                REQUIRE(w.store(0, 0));
                g.order("both are in his holster");
                const Soul first = w.find(w.in_slot(0))->soul, other = first == a ? b : a;
                REQUIRE(w.draw_one(0, 0) && w.draw(1, 0));
                for (int i = 0; i < frames; i++) g.tick();
                if (both) REQUIRE(w.put_in_bag(1, g.thing(puts, bag)));
                REQUIRE(w.put_in_bag(0, g.thing(puts, bag)));
                g.order("they are in the bag");
                CHECK_EQ(g.there(first), 1);
                CHECK_EQ(g.there(other), 1);
                CHECK(g.told_in(bag, first));
                CHECK(both ? g.told_in(bag, other) : g.holds(puts, other));
            }
}

/// A guest has a shut bag in his hand beside an enemy: for the host it is a club like everything else, and her physics moves what stands there for it (led.cpp). As soon as he opens it, it goes with his hand again, all that is
/// in it is seen, hands reach into it, and nobody strikes with it, whoever asks for that.
TEST(Open_WhoLooksIntoItStrikesNobody) {
    for (const bool seen : {false, true}) {
        Hall g(3);
        std::vector<Soul> in;
        const Soul bag = g.open_bag(1, {kMagazine, kGun, kJunk}, in);
        Core& hosts = *g.at(0).core;
        const EntityId id = g.entity(bag);
        for (int turn = 0; turn < 3; turn++) {
            CHECK_EQ(hosts.lead(id), Thing(0));
            REQUIRE(g.world(1).open_bag(1));
            for (int i = 0; i < 60; i++) hosts.lead(id), g.tick();
            CHECK(hosts.lead(id) != 0 && g.world(0).find_soul(bag)->stand == Object::Stand::Led && !g.world(0).find_soul(bag)->in_hand);
            hosts.show_led(id, seen);
            g.run(0.3);
            REQUIRE(g.world(1).open_bag(1));
            for (int i = 0; i < 40; i++) hosts.lead(id), hosts.show_led(id, seen), g.tick();
            const Object* here = g.world(0).find_soul(bag);
            CHECK_MSG(here->stand == Object::Stand::Rails && here->in_hand && here->open && !here->unseen && !here->hidden, "turn %d: %s", turn, g.world(0).describe(here->id).c_str());
            g.order("he looks into it");
            CHECK_EQ(g.inside(0, bag).size(), size_t(3 - turn));
            REQUIRE(g.reach_for(0, bag, in[size_t(turn)]));
            g.order("and she takes something out of it");
            CHECK(g.holds(0, in[size_t(turn)]));
            g.world(0).release(0);
            g.order("it lies there");
        }
    }
}

/// He grips something that has gone out of there a moment ago and that his machine still shows, and in the same frame his game makes something else of which nobody says where it comes from. That has nothing to do with it,
/// and stays.
TEST(Open_SomethingNewInTheSameFrame) {
    for (const auto [has, takes] : kWho) {
        Hall g(3);
        std::vector<Soul> in;
        const Soul bag = g.open_bag(has, {kGun, kJunk}, in);
        g.world(takes).mischief.slowest_build = 400;  // the change waits for something to be loaded
        REQUIRE(g.reach_for(has, bag, in[0]));
        REQUIRE(g.until(3, [&] { return !g.told_in(bag, in[0]); }));
        g.run(0.3);
        REQUIRE(g.reach_for(takes, bag, in[0]));
        const Soul fresh = g.world(takes).find(g.make(takes, kMagazine))->soul;
        g.tick();
        g.world(takes).mischief.slowest_build = 1;
        g.order("he has reached for what is not there");
        CHECK_EQ(g.there(fresh), 1);
        CHECK_EQ(g.there(in[0]), 1);
        CHECK(g.holds(has, in[0]));
    }
}

/// A shell lies there. He puts it on one of his own in his bag in the moment in which a friend's hand closes around it: the friend has it, and his own lies in the bag as before. The game lets a stack out as a whole.
TEST(Open_AFriendGetsTheShellThatHePutsOnHis) {
    int friends = 0, his = 0;
    for (const auto [has, takes] : kWho)
        for (const bool lies : {false, true})
            for (int apart = -9; apart <= 9; apart++) {
                Hall g(3, {.mischief = {.stacks = 1}});
                std::vector<Soul> in;
                const Soul shell = g.lying(has, kRound), bag = g.open_bag(has, {kRound, kJunk}, in);
                if (lies) g.world(has).release(1), g.order("the bag lies there");
                REQUIRE(g.grab(has, shell));
                g.run(0.5);
                const auto puts = [&] { g.world(has).put_in_bag(0, g.thing(has, bag)), g.world(has).release(0); };
                const auto reaches = [&] { g.world(takes).grab_handle(0, g.entity(shell)); };
                apart < 0 ? reaches() : puts();
                for (int i = 0; i < std::abs(apart); i++) g.tick();
                apart < 0 ? puts() : reaches();
                g.order(testing::format("%d has it, lies %d, %d frames", has, lies, apart).c_str());
                for (Soul s : {shell, in[0], in[1]}) CHECK_MSG(g.there(s) == 1, "%d has it, lies %d, %d frames: #%u is there %d times", has, lies, apart, s, g.there(s));
                CHECK(g.told_in(bag, in[0]));
                (g.told_in(bag, shell) ? his : friends)++;
            }
    CHECK_MSG(friends > 10 && his > 10, "%d times the friend has it, %d times it is in the bag", friends, his);
}

/// Out of the open bag in his own hand he takes a magazine, clips it to one that lies there, and puts both into the bag, all before the host has answered. The one was in there and the other one lay about for everybody: neither
/// may wait for the other, or nothing is told of this bag any more.
TEST(Open_BackIntoHisOwnWithSomethingThatLayThere) {
    for (int has = 0; has < 3; has++)
        for (const bool lies : {false, true})
            for (int joins = 1; joins <= 7; joins += 2)
                for (int back = 1; back <= 11; back += 2) {
                    Hall g(3);
                    std::vector<Soul> in;
                    const Soul other = g.lying((has + 1) % 3, kMagazine), bag = g.open_bag(has, {kMagazine, kJunk}, in);
                    if (lies) g.world(has).release(1), g.order("the bag lies there");
                    World& w = g.world(has);
                    REQUIRE(g.reach_for(has, bag, in[0]));
                    for (int i = 0; i < joins; i++) g.tick();
                    REQUIRE(w.join(0, g.thing(has, other), false, false));
                    for (int i = 0; i < back; i++) g.tick();
                    REQUIRE(w.put_in_bag(0, g.thing(has, bag)));
                    w.release(0);
                    g.order(testing::format("%d has it, lies %d, %d and %d frames: both are in the bag", has, lies, joins, back).c_str());
                    for (Soul s : {in[0], in[1], other}) CHECK_MSG(g.there(s) == 1 && g.told_in(bag, s) && !g.entity(s), "%d has it, lies %d, %d and %d frames: #%u is there %d times", has, lies, joins, back, s, g.there(s));
                }
}

/// One takes the thing out that the other one is just putting in; both put something into the same cell; and somebody takes out what has only just come into his hand from there.
TEST(Open_InAndOutAtOnce) {
    for (const auto [has, puts] : kWho)
        for (int wait = 0; wait < 20; wait += 2) {
            Hall g(3, {.seed = u64(wait + 1)});
            const int third = 3 - has - puts;
            std::vector<Soul> in;
            const Soul a = g.lying(puts, kGun), b = g.lying(third, kSight);
            const Soul bag = g.open_bag(has, {kMagazine, kJunk}, in);
            REQUIRE(g.grab(puts, a) && g.grab(third, b));
            g.run(0.5);
            REQUIRE(g.world(puts).put_in_bag(0, g.thing(puts, bag)) && g.world(third).put_in_bag(0, g.thing(third, bag)));
            for (int i = 0; i < wait; i++) g.tick();
            // He has thought better of it. And the others want the same.
            g.reach_for(puts, bag, a);
            g.tick();
            g.reach_for(has, bag, a);
            g.reach_for(third, bag, a, 1);
            g.order("one of them has it");
            for (Soul s : {a, b, in[0], in[1]}) CHECK_MSG(g.there(s) == 1, "%d frames: #%u is there %d times", wait, s, g.there(s));
        }
}

/// The world, the session or one of them ends while it is on its way into his bag.
TEST(Open_ItEndsOnItsWayIn) {
    for (const auto [has, puts] : kWho)
        for (int how = 0; how < 5; how++)
            for (int frames = 0; frames < 14; frames += kSlowBuild ? 6 : 2) {
                Hall g(3, {.seed = u64(1 + frames), .hub = how == 3 || how == 4});
                std::vector<Soul> in;
                const Soul what = g.lying(puts, kGun);
                const Soul bag = g.open_bag(has, {kMagazine, kJunk}, in);
                REQUIRE(g.grab(puts, what));
                g.run(0.5);
                REQUIRE(g.world(puts).put_in_bag(0, g.thing(puts, bag)));
                for (int i = 0; i < frames; i++) g.tick();
                switch (how) {
                    case 0:
                        g.change_scene();
                        REQUIRE(g.until(20, [&] { return g.everybody_in(); }));
                        break;
                    case 1:
                        if (!has) continue;
                        REQUIRE(g.until(6, [&] { return g.at(has).say_goodbye(); }));
                        g.at(has).leave();
                        break;
                    case 2:
                        if (!puts) continue;
                        REQUIRE(g.until(6, [&] { return g.at(puts).say_goodbye(); }));
                        g.at(puts).leave();
                        break;
                    case 3:
                        if (!has && !puts) continue;
                        g.lose_one_and_look(has ? has : puts);
                        break;
                    case 4:
                        g.close_the_game();
                        g.run(3);
                        g.check_what_is_left();
                        break;
                }
                if (how < 3) g.settle();
                REQUIRE_MSG(g.ok(), "%d has it, %d puts it in, end %d after %d frames:%s", has, puts, how, frames, g.report().c_str());
            }
}

// ---- what random evenings have found, each in the moment that it needs

/// Every machine has made this one for the level by itself. The host puts hers into a guest's bag and closes her game before he has said that it is in there: it is hers then, with the bag, once.
TEST(Open_WhatTheLevelHasMadeGoesInAndItEnds) {
    for (int frames = 0; frames < 24; frames++) {
        Hall g(3, {.way = {.latency = 0.05}}, 1);
        const Soul what = g.key_souls.at(g.key(0));
        std::vector<Soul> in;
        const Soul bag = g.open_bag(1, {kMagazine}, in);
        REQUIRE(g.grab(0, what));
        g.run(0.5);
        REQUIRE(g.world(0).put_in_bag(0, g.thing(0, bag)));
        for (int i = 0; i < frames; i++) g.tick();
        g.host().core->session_ended(true);
        g.host().registry.reset();
        std::map<Soul, int> count;
        g.world(0).souls(count);
        CHECK_MSG(count[what] == 1, "%d frames later: the host has it %d times", frames, count[what]);
    }
}

/// He takes out again what he has just put in, before he has heard what has become of it. `shut`: it has not gone in at all, and lies before the bag.
TEST(Open_BackOutOfItAtOnce) {
    for (const auto [has, puts] : kWho)
        for (const bool shut : {false, true})
            for (int wait = 0; wait < 30; wait += 2) {
                Hall g(3, {.way = {.latency = 0.06}});
                std::vector<Soul> in;
                const Soul what = g.lying(puts, kGun);
                const Soul bag = g.open_bag(has, {kJunk}, in);
                REQUIRE(g.grab(puts, what));
                g.run(0.5);
                if (shut) REQUIRE(g.world(has).open_bag(1));
                REQUIRE(g.world(puts).put_in_bag(0, g.thing(puts, bag)));
                for (int i = 0; i < wait; i++) g.tick();
                g.reach_for(puts, bag, what);
                g.order("he has thought better of it");
                for (Soul s : {what, in[0]}) CHECK_MSG(g.there(s) == 1, "shut %d, %d frames: #%u is there %d times", shut, wait, s, g.there(s));
            }
}

/// He pulls the magazine out of a gun and lets go of it over the bag, all in one frame. Only that goes in, and the other one stays his. And both together stay together.
TEST(Open_OffAGunAndIntoIt) {
    for (const auto [has, puts] : kWho)
        for (int seed = 1; seed < 9; seed++) {
            Hall g(3, {.seed = u64(seed)});
            std::vector<Soul> in;
            const Soul gun = g.lying(puts, kGun), magazine = g.lying(puts, kMagazine), bag = g.open_bag(has, {kJunk}, in);
            World& w = g.world(puts);
            REQUIRE(g.grab(puts, magazine));
            g.run(0.3);
            REQUIRE(w.join(0, g.thing(puts, gun)) || g.until(1, [&] { return w.join(0, g.thing(puts, gun)); }));
            g.run(0.5);
            if (!w.holds(0)) REQUIRE(g.grab(puts, gun));
            g.order("they are joined");
            const bool apart = seed % 4 != 0;
            if (apart) REQUIRE(w.split(0));
            const Soul what = w.find(w.in_hand(0).front())->soul;
            REQUIRE(w.put_in_bag(0, g.thing(puts, bag)));
            g.order("it is in there");
            for (Soul s : {gun, magazine, in[0]}) CHECK_MSG(g.there(s) == 1, "seed %d: #%u is there %d times", seed, s, g.there(s));
            const std::vector<Soul> lies = g.inside(has, bag);
            for (Soul s : {gun, magazine}) {
                const bool there = std::find(lies.begin(), lies.end(), s) != lies.end();
                CHECK_MSG(there == (s == what || !apart), "seed %d: #%u is %s", seed, s, there ? "in it" : "not in it");
            }
            if (!apart) CHECK_EQ(g.world(has).find_soul(gun)->group, g.world(has).find_soul(magazine)->group);
        }
}

/// The way out hangs on a card. Somebody has it out of a friend's bag, puts it into his own and that on his back, before he has heard that the friend himself was faster.
TEST(Open_ACardIntoTheBagOnHisBack) {
    for (const auto [has, takes] : kWho)
        for (int first = -6; first <= 6; first += 2)
            for (const int gap : {1, 4, 9}) {
                Hall g(3, {.way = {.latency = 0.05}});
                std::vector<Soul> in;
                World& w = g.world(takes);
                const Soul own = g.lying(takes, kBag), bag = g.open_bag(has, {kCard, kJunk}, in);
                REQUIRE(g.grab(takes, own, 1));
                g.run(0.5);
                if (first < 0) g.reach_for(has, bag, in[0]);
                for (int i = first; i < 0; i++) g.tick();
                if (g.reach_for(takes, bag, in[0])) {
                    for (int i = 0; i < first; i++) g.tick();
                    if (first >= 0) g.reach_for(has, bag, in[0]);
                    for (int i = 0; i < gap; i++) g.tick();
                    w.put_in_bag(0, g.thing(takes, own));
                    for (int i = 0; i < gap; i++) g.tick();
                    w.wear(1);
                }
                g.order("one of them has the card");
                for (Soul s : {in[0], in[1], bag}) CHECK_MSG(g.there(s) == 1, "%d and %d frames: #%u is there %d times", first, gap, s, g.there(s));
            }
}

/// Out of a bag, whoever has it, and onto a gun at once that somebody else is just picking up: he loses the gun, and not what he has joined to it.
TEST(Open_OntoAGunThatHeDoesNotGet) {
    for (const auto [has, takes] : kWho)
        for (const bool lies : {false, true})
            for (int apart = -8; apart <= 8; apart += 2) {
                Hall g(3, {.way = {.latency = 0.05}});
                std::vector<Soul> in;
                const int third = 3 - has - takes;
                const Soul gun = g.lying(third, kGun), bag = g.open_bag(has, {kMagazine, kJunk}, in);
                if (lies) g.world(has).release(1), g.order("the bag lies there");
                World& w = g.world(takes);
                const auto joins = [&] { return g.reach_for(takes, bag, in[0]) && w.join(0, g.thing(takes, gun)); };
                if (apart < 0) g.grab(third, gun);
                for (int i = apart; i < 0; i++) g.tick();
                joins();
                for (int i = 0; i < apart; i++) g.tick();
                if (apart >= 0) g.grab(third, gun);
                g.order("he had it on the gun for a moment");
                for (Soul s : {in[0], in[1], gun}) CHECK_MSG(g.there(s) == 1, "lies %d, %d frames: #%u is there %d times", lies, apart, s, g.there(s));
            }
}

/// The hand is faster than the mod can be: it takes it in the frame in which it has come.
TEST(Open_OutInTheFrameInWhichItHasComeIn) {
    for (const auto [has, takes] : kWho) {
        Hall g;
        std::vector<Soul> in;
        const Soul what = g.lying(has, kGun), bag = g.open_bag(has, {kJunk}, in);
        REQUIRE(g.grab(has, what));
        g.run(0.5);
        REQUIRE(g.world(has).put_in_bag(0, g.thing(has, bag)));
        CHECK(g.until(2, [&] { return g.reach_for(takes, bag, what); }));
        g.order("he has it");
        CHECK(g.holds(takes, what));
        CHECK_EQ(g.there(what), 1);
    }
}

/// The game does not let the bag on his machine be changed, so another one is made for it while he still waits for the answer. That one has everything in it again.
TEST(Open_AnotherBagStandsThereMeanwhile) {
    int new_ones = 0;
    for (const auto [has, takes] : kWho)
        for (int wait = 0; wait < 16; wait += 2) {
            Hall g(3, {.way = {.latency = 0.12}});
            World& w = g.world(takes);
            std::vector<Soul> in;
            const Soul other = g.lying(has, kSight), bag = g.open_bag(has, {kGun, kJunk}, in);
            REQUIRE(g.grab(has, other));
            g.run(0.5);
            const Thing old = g.real_bag(takes, bag)->id;
            const int failed = w.failed_builds;
            w.mischief.build_fails = 1;
            REQUIRE(g.world(has).put_in_bag(0, g.thing(has, bag)));
            const auto tick = [&] {
                g.tick();
                if (w.failed_builds > failed) w.mischief.build_fails = 0;
            };
            for (int i = 0; i < wait; i++) tick();
            REQUIRE(g.reach_for(takes, bag, in[0]) || g.until(1, [&] { return g.reach_for(takes, bag, in[0]); }));
            for (int i = 0; i < 60; i++) {
                tick();
                const std::vector<Soul> lies = g.inside(takes, bag);
                CHECK_MSG(!(g.holds(takes, in[0]) && std::find(lies.begin(), lies.end(), in[0]) != lies.end()), "waits %d, frame %d: he has it in his hand, and it is in the bag", wait, i);
            }
            new_ones += g.real_bag(takes, bag) && g.real_bag(takes, bag)->id != old;
            g.order("there is one of it");
            for (Soul s : {in[0], in[1], other}) CHECK_MSG(g.there(s) == 1, "waits %d: #%u is there %d times", wait, s, g.there(s));
        }
    CHECK_MSG(new_ones > 6, "another one was made %d times", new_ones);
}

/// The content of the bag still says how it was when he picked it up. He shuts it, opens it again and lets go in the same moment: nothing about it has changed for the registry.
TEST(Open_AsItIsWhenHeLetsGo) {
    for (int has = 0; has < 2; has++)
        for (const bool open : {false, true}) {
            Hall g;
            std::vector<Soul> in;
            const Soul bag = g.open_bag(has, {kJunk}, in);
            World& his = g.world(has);
            if (!open) REQUIRE(his.open_bag(1));
            his.release(1);
            g.order("it lies there");
            REQUIRE(g.grab(has, bag, 1));
            g.run(1);
            REQUIRE(his.open_bag(1));
            g.run(1);
            REQUIRE(his.open_bag(1));
            his.release(1);
            g.order("it lies there again");
            for (int i = 0; i < 3; i++) CHECK_MSG(g.real_bag(i, bag) && g.real_bag(i, bag)->open == open, "machine %d", i);
        }
}

/// A box out of a friend's bag, and he opens it before that one has answered. What was in it is there once, whatever becomes of the bag.
TEST(Open_ABoxThatIsUsedUpAtOnce) {
    for (const auto [has, takes] : kWho)
        for (int deed = 0; deed < 3; deed++)
            for (int apart = -8; apart <= 8; apart++) {
                Hall g(3, {.way = {.latency = 0.06}});
                std::vector<Soul> in;
                const Soul other = g.lying(has, kSight), bag = g.open_bag(has, {kBox, kJunk}, in);
                const std::vector<Soul> rounds = g.world(has).find_soul(in[0])->rounds;
                REQUIRE(!rounds.empty() && g.grab(has, other));
                g.run(0.5);
                const auto does = [&] {
                    if (deed != 1) g.world(has).put_in_bag(0, g.thing(has, bag));
                    if (deed != 0) g.world(has).release(1);
                };
                const auto uses = [&] {
                    REQUIRE(g.reach_for(takes, bag, in[0]));
                    REQUIRE(g.world(takes).open_box(0));
                };
                apart < 0 ? does() : uses();
                for (int i = 0; i < std::abs(apart); i++) g.tick();
                apart < 0 ? uses() : does();
                g.order("its rounds are out");
                for (Soul s : rounds) CHECK_MSG(g.there(s) == 1, "deed %d, %d frames: round #%u is there %d times", deed, apart, s, g.there(s));
                for (Soul s : {in[1], other}) CHECK_MSG(g.there(s) == 1, "deed %d, %d frames: #%u is there %d times", deed, apart, s, g.there(s));
            }
}

/// He has something out of the bag, and with the other hand he takes the bag itself, which its owner lets go of in this moment.
TEST(Open_BothHandsAtTheSameBag) {
    for (const auto [has, takes] : kWho)
        for (const int gap : {1, 4, 9})
            for (int apart = -8; apart <= 12; apart += 2) {
                Hall g(3, {.way = {.latency = 0.04}});
                std::vector<Soul> in;
                const Soul bag = g.open_bag(has, {kGun, kJunk}, in);
                if (apart < 0) g.world(has).release(1);
                for (int i = apart; i < 0; i++) g.tick();
                REQUIRE(g.reach_for(takes, bag, in[0]));
                for (int i = 0; i < 24; i++) {
                    if (i == apart) g.world(has).release(1);
                    if (i == gap) g.grab(takes, bag, 1);
                    g.tick();
                }
                g.order("he has both");
                for (Soul s : {in[0], in[1], bag}) CHECK_MSG(g.there(s) == 1, "%d and %d frames: #%u is there %d times", gap, apart, s, g.there(s));
            }
}

/// He puts it back before the answer has come, its owner lets go of the bag, and somebody else is faster at that. Then he gets the bag after all, and it has to be complete.
TEST(Open_PutBackBeforeTheAnswer) {
    for (const auto [has, takes] : kWho)
        for (int lets_go = 0; lets_go < 16; lets_go += 3)
            for (int wants = 4; wants < 40; wants += 4) {
                Hall g(3, {.way = {.latency = 0.05}});
                const int third = 3 - has - takes;
                std::vector<Soul> in;
                const Soul bag = g.open_bag(has, {kGun, kJunk}, in);
                REQUIRE(g.reach_for(takes, bag, in[0]));
                for (int i = 0; i < 60; i++) {
                    if (i == 6) g.world(takes).put_in_bag(0, g.thing(takes, bag));
                    if (i == lets_go) g.world(has).release(1);
                    if (i == lets_go + 8) g.grab(third, bag);
                    if (i == lets_go + 9) g.world(third).release(0);
                    if (i > lets_go + 8 && i % wants == 0 && !g.world(takes).holds(1)) g.grab(takes, bag, 1);
                    g.tick();
                }
                g.order("it is in there again");
                for (Soul s : {in[0], in[1], bag}) CHECK_MSG(g.there(s) == 1, "%d and %d frames: #%u is there %d times", lets_go, wants, s, g.there(s));
            }
}

/// Somebody else has had it out of the bag already when the bag itself comes to him who has asked for both.
TEST(Open_TheBagComesWithoutIt) {
    for (const auto [has, takes] : kWho)
        for (int bag_at = 0; bag_at < 12; bag_at += 2)
            for (int thing_at = 0; thing_at < 24; thing_at += 2) {
                Hall g(3, {.way = {.latency = 0.05}});
                const int third = 3 - has - takes;
                std::vector<Soul> in;
                const Soul bag = g.open_bag(has, {kGun, kJunk}, in);
                REQUIRE(g.reach_for(third, bag, in[0]));
                for (int i = 0; i < 26; i++) {
                    if (i == bag_at) g.grab(takes, bag, 1);
                    if (i == thing_at) g.reach_for(takes, bag, in[0]);
                    g.tick();
                }
                g.order("one of them has it");
                for (Soul s : {in[0], in[1], bag}) CHECK_MSG(g.there(s) == 1, "%d and %d frames: #%u is there %d times", bag_at, thing_at, s, g.there(s));
            }
}

/// The host goes on, and until the next level is there he stands in the old scene still, with her open bag before him. The shell in his hand he puts on hers in there: his own comes out again, and hers stays
/// what it is, in a bag that is over. Also when the game does not take the two apart; else hers would lie there loose, and the hub would collect it for him.
TEST(Open_HePutsHisOnHersWhileTheNextLevelLoads) {
    for (const bool hub : {false, true})
        for (int wait = 0; wait < 16; wait += 3) {
            Rules r{.hub = hub};
            r.mischief.stacks = 1, r.mischief.refuses_to_split = wait % 2;
            Hall g(3, r);
            std::vector<Soul> in;
            const Soul bag = g.open_bag(0, {kRound, kJunk}, in), his = g.lying(1, kRound);
            g.world(0).release(1);
            g.order("his own lies there");
            REQUIRE(g.grab(1, his));
            g.run(0.3);
            const Thing hers = g.thing(1, bag);
            g.change_scene();
            bool put = false;
            for (int i = 0; i < 40; i++) {
                if (i >= wait && !put && g.world(1).find(hers)) put = g.world(1).put_in_bag(0, hers);
                g.tick();
            }
            REQUIRE(g.until(20, [&] { return g.everybody_in(); }));
            g.order("in the next level");
            CHECK_MSG(g.there(in[0]) <= 1 && g.there(his) == 1, "hub %d, %d frames: hers is there %d times, his %d", hub, wait, g.there(in[0]), g.there(his));
        }
}

// ---- blades (COMBAT.md, 14): what a pack is made of can be cut, and a knife can have a piece of meat on it

/// Her knife sticks in her bag that lies there open, and he takes something out of it. For whoever plays alone it stays in there. In a level both are his afterwards, as the bag was before; in the hub
/// he has only borrowed them, and both are hers again.
TEST(Open_AKnifeInTheBagThatLiesThere) {
    for (const bool hub : {false, true})
        for (const int whose : {0, 1}) {
            Hall g(3, {.hub = hub});
            const int other = whose + 1;
            std::vector<Soul> in;
            const Soul bag = g.open_bag(whose, {kMagazine, kSight}, in), knife = g.lying(whose, kJunk);
            g.world(whose).release(1);
            g.order("the bag lies there");
            g.world(whose).goes_into(g.thing(whose, knife), g.thing(whose, bag));
            g.order("her knife sticks in it");
            CHECK_EQ(g.host().core->stuck(g.entity(knife)).body, g.entity(bag));
            REQUIRE(g.reach_for(other, bag, in[0]));
            g.order("he has taken something out");
            CHECK(g.holds(other, in[0]));
            const int now = hub ? whose : other;
            CHECK_MSG(g.owner(bag) == now && g.owner(knife) == now, "hub %d: the bag is of %d, the knife of %d", hub, int(g.owner(bag)), int(g.owner(knife)));
            CHECK_MSG(g.world(now).find_soul(knife)->on_it == g.thing(now, bag), "hub %d: the knife has fallen out of it", hub);
            CHECK_EQ(g.host().core->stuck(g.entity(knife)).body, g.entity(bag));
            for (int i = 0; i < 3; i++) CHECK(g.world(i).crimes.empty());
        }
}

/// Who takes hold of the knife gets the knife. In a level the bag that lies there goes along, as with a touch; in the hub it is hers with all that is in it, also when she has the knife in her hand.
TEST(Open_WhoTakesTheKnifeOutOfTheBag) {
    for (const bool hub : {false, true})
        for (const bool in_her_hand : {false, true}) {
            Hall g(3, {.hub = hub});
            std::vector<Soul> in;
            const Soul bag = g.open_bag(1, {kMagazine}, in), knife = g.lying(1, kJunk);
            g.world(1).release(1);
            g.order("the bag lies there");
            if (in_her_hand) REQUIRE(g.grab(1, knife));
            g.run(0.5);
            g.world(1).goes_into(g.thing(1, knife), g.thing(1, bag));
            g.goes_on("her knife sticks in it");
            CHECK_EQ(g.host().core->stuck(g.entity(knife)).body, g.entity(bag));
            REQUIRE(in_her_hand ? g.world(2).grab_handle(0, g.entity(knife)) : g.grab(2, knife));
            g.goes_on("he has the knife");
            CHECK(g.holds(2, knife) && g.owner(knife) == 2);
            CHECK_EQ(int(g.owner(bag)), hub ? 1 : 2);
            CHECK(g.told_in(bag, in[0]));
            for (int i = 0; i < 3; i++) CHECK(g.world(i).crimes.empty());
        }
}

/// She holds it open, with her knife in it. Whatever the others do in there, and whatever is made of that on their machines, it stays in it, and who gets the bag has the knife with it. It is no sign that the
/// bag comes back to her: what she takes out of it a moment later is asked for.
TEST(Open_AKnifeInTheBagInHerHand) {
    for (const int whose : {0, 1}) {
        Hall g(3);
        const int other = whose + 1;
        std::vector<Soul> in;
        const Soul bag = g.open_bag(whose, {kMagazine, kSight, kJunk}, in), knife = g.lying(whose, kJunk), more = g.lying(other, kMagazine);
        g.order("two more things");
        g.world(whose).goes_into(g.thing(whose, knife), g.thing(whose, bag));
        g.goes_on("her knife sticks in it");
        const auto sticks = [&](int who, const char* when) {
            CHECK_MSG(g.world(who).find_soul(knife)->on_it == g.thing(who, bag), "%s: the knife has fallen out of it", when);
            CHECK_EQ(g.host().core->stuck(g.entity(knife)).body, g.entity(bag));
        };
        sticks(whose, "in the beginning");
        REQUIRE(g.reach_for(other, bag, in[0]));
        g.goes_on("he has taken something out");
        CHECK(g.holds(other, in[0]));
        sticks(whose, "one thing out");
        g.world(other).release(0);
        REQUIRE(g.grab(other, more));
        g.run(0.3);
        REQUIRE(g.world(other).put_in_bag(0, g.thing(other, bag)));
        g.goes_on("he has put something in");
        CHECK(g.told_in(bag, more));
        sticks(whose, "one thing in");
        REQUIRE(g.grab(other, bag));
        REQUIRE(g.until(2, [&] { return g.owner(bag) == other; }));
        // Her other hand is in it still, and a moment later once more.
        g.reach_for(whose, bag, in[1]);
        g.goes_on("he has the bag");
        CHECK(g.holds(other, bag) && g.owner(knife) == other);
        sticks(other, "in his hand");
        CHECK_EQ(g.there(in[1]), 1);
        g.world(whose).release(0);
        REQUIRE(g.reach_for(whose, bag, in[2]));
        g.goes_on("her hand in his bag");
        CHECK(g.holds(whose, in[2]) && g.there(in[2]) == 1);
        sticks(other, "one more out");
        for (int i = 0; i < 3; i++) CHECK(g.world(i).crimes.empty());
    }
}

/// His knife with a piece of meat on it goes into her bag: only the knife. The meat stays outside, once, and his. And the knife that comes out of the bag again has nothing on it.
TEST(Open_AKnifeWithMeatOnIt) {
    for (const int whose : {0, 1})
        for (const bool lies : {false, true}) {
            Hall g(3);
            const int other = whose + 1;
            std::vector<Soul> in;
            const Soul bag = g.open_bag(whose, {kMagazine}, in), knife = g.lying(other, kJunk), meat = g.lying(other, kJunk);
            if (lies) g.world(whose).release(1);
            REQUIRE(g.grab(other, knife));
            g.run(0.3);
            g.world(other).goes_into(g.thing(other, knife), g.thing(other, meat));
            g.goes_on("a piece of meat on his knife");
            CHECK_EQ(g.host().core->stuck(g.entity(knife)).body, g.entity(meat));
            const EntityId was = g.entity(meat);
            REQUIRE(g.world(other).put_in_bag(0, g.thing(other, bag)));
            g.order("the knife is in her bag");
            CHECK(g.told_in(bag, knife) && !g.told_in(bag, meat));
            CHECK(g.entity(meat) == was && g.owner(meat) == other && g.told_beside(meat) == 1);
            CHECK(!g.host().core->stuck(was));
            REQUIRE(g.reach_for(whose == 1 ? 0 : 2, bag, knife));
            g.order("a third one has taken it out");
            CHECK(g.holds(whose == 1 ? 0 : 2, knife) && !g.host().core->stuck(g.entity(knife)));
            CHECK(g.owner(meat) == other);
            for (int i = 0; i < 3; i++) CHECK(g.world(i).crimes.empty());
        }
}

/// What he has just taken out of her bag he drives into something at once, before he hears that it is his: into a piece of meat of his own, or it is the meat, and his own knife goes into it. When he gets it
/// the two are joined for everybody; when he does not his own is still there.
TEST(Open_HeSkewersItBeforeTheAnswer) {
    for (const bool gets_it : {true, false})
        for (const bool out_of_it_comes_the_knife : {true, false}) {
            Hall g(3);
            std::vector<Soul> in;
            const Soul bag = g.open_bag(0, {kJunk, kMagazine}, in), his = g.lying(1, kJunk);
            g.order("his own lies there");
            if (!gets_it) REQUIRE(g.world(0).take_from_bag(0, g.thing(0, bag), 0));
            REQUIRE(g.reach_for(1, bag, in[0]));
            const Thing out = g.thing(1, in[0]), own = g.thing(1, his);
            g.world(1).goes_into(out_of_it_comes_the_knife ? out : own, out_of_it_comes_the_knife ? own : out);
            g.goes_on("it is settled");
            CHECK_EQ(g.holds(1, in[0]), gets_it);
            CHECK(g.there(his) == 1 && g.owner(his) == 1 && g.there(in[0]) == 1);
            const Soul blade = out_of_it_comes_the_knife ? in[0] : his, on = out_of_it_comes_the_knife ? his : in[0];
            if (gets_it) CHECK_EQ(g.host().core->stuck(g.entity(blade)).body, g.entity(on));
            else CHECK(!g.host().core->stuck(g.entity(his)));
            for (int i = 0; i < 3; i++) CHECK(g.world(i).crimes.empty());
        }
}

}  // namespace coop::items
