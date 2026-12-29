// What one player has out of a pack that not everybody has: he has it as if he were alone, the others hear nothing of it, and it stays with him when somebody else gets what it was on or in.
#include <algorithm>
#include <vector>

#include "game.hpp"
#include "game/schema.hpp"

namespace coop::items {

namespace {

struct Pack : Game {
    explicit Pack(int players = 2, Rules r = {}, int enemies = 0, const std::source_location& test = std::source_location::current()) : Game(players, level(r, enemies), test) {}
    static Rules level(Rules r, int enemies) {
        r.loose = r.keyed = 0;
        r.enemies = enemies;
        return r;
    }
    /// A thing that only this one has.
    Soul own(int who, u16 def) {
        const Thing t = make(who, def);
        const Soul s = world(who).find(t)->soul;
        world(who).only_mine.insert(s);
        return s;
    }
    bool known(Soul s) { return entity(s) != 0; }
    /// It is his, and nobody else has heard of it.
    void his_alone(int who, Soul s, const char* when) {
        order(when);
        const Object* o = world(who).find_soul(s, true);
        REQUIRE_MSG(o != nullptr, "%s: it is gone", when);
        CHECK_MSG(o->stand == Object::Stand::Live, "%s: %s", when, world(who).describe(o->id).c_str());
        CHECK_MSG(!known(s), "%s: it is told", when);
        for (int i = 0; i < rules.players; i++)
            if (i != who) CHECK_MSG(world(i).pictures(s) == 0 && !world(i).find_soul(s), "%s: %d has it as well", when, i);
    }
    void take(int who, Soul s, int hand = 0) {
        REQUIRE(holds(who, s) || grab(who, s, hand));
        step(0.4);
    }
    void joins(int who, Soul what, Soul onto) {
        take(who, onto, 1);
        take(who, what, 0);
        REQUIRE(world(who).join(0, thing(who, onto)));
        step(0.4);
        world(who).release(0);
    }
    /// He puts it into this bag, which lies there.
    void into(int who, Soul s, Soul bag) {
        take(who, s);
        REQUIRE(world(who).put_in_bag(0, thing(who, bag)));
        step(0.4);
        world(who).release(0);
    }
    bool in_it(int who, Soul s, Soul bag) {
        const Object *o = world(who).find_soul(s, true), *b = world(who).find_soul(bag);
        return o && b && world(who).where(o->id).inside == b->id;
    }
    /// In his hand, in a holster or in his stash, or in a bag that is there or on his back, or joined to what is there.
    bool on_him(int who, Soul s) {
        const Object* o = world(who).find_soul(s, true);
        if (!o || o->stand != Object::Stand::Live) return false;
        const Spot spot = world(who).where(o->id);
        if (spot.in == Spot::In::Slot || (spot.in == Spot::In::Private && (spot.on_me || !spot.inside))) return true;
        std::vector<Thing> group;
        world(who).group(o->id, group);
        for (int h = 0; h < 2; h++)
            for (Thing t : world(who).in_hand(h))
                if (std::find(group.begin(), group.end(), t) != group.end()) return true;
        const Object* bag = spot.in == Spot::In::Private ? world(who).find(spot.inside) : nullptr;
        return bag && on_him(who, bag->soul);
    }
    /// How often it is there for real on the machines of the two guests.
    int at_the_guests(Soul s) {
        int n = 0;
        for (auto& m : machines) {
            if (!m || !m->world || m == machines[0]) continue;
            std::map<Soul, int> count;
            m->world->souls(count);
            n += count[s];
        }
        return n;
    }
    size_t joined(int who, Soul s) {
        const Object* o = world(who).find_soul(s);
        return !o ? 0 : o->group ? o->group->size() : 1;
    }
};

}  // namespace

TEST(OnlyHere_HeHasItAsIfHeWereAlone) {
    for (const int who : {0, 1}) {
        Pack g(3);
        const Soul gun = g.own(who, kGun);
        g.his_alone(who, gun, "it lies there");
        g.take(who, gun);
        g.his_alone(who, gun, "in his hand");
        CHECK(g.holds(who, gun));
        REQUIRE(g.world(who).store(0, 2));
        g.his_alone(who, gun, "in a holster");
        REQUIRE(g.world(who).draw(0, 2));
        g.world(who).release(0, true);
        g.his_alone(who, gun, "thrown");
        g.take(who, gun);
        REQUIRE(g.world(who).put_in_stash(0));
        g.order("in his stash");
        REQUIRE(g.world(who).take_from_stash(0));
        g.his_alone(who, gun, "and out of it");
        // Ordinary things go on beside it.
        const Soul other = g.lying(who, kGun);
        CHECK(g.known(other) && g.world(2).pictures(other) == 1);
    }
}

TEST(OnlyHere_NothingIsToldThatNobodyCanBuild) {
    // All its pieces are his alone, and there is nothing to give up either.
    Pack g(2);
    const Soul gun = g.own(1, kGun), sight = g.own(1, kSight);
    g.joins(1, sight, gun);
    g.his_alone(1, gun, "both of them");
    g.his_alone(1, sight, "both of them");
    for (int i = 0; i < 2; i++) CHECK_EQ(int(g.at(i).core->troubles().build_failed + g.at(i).core->troubles().given_up), 0);
}

TEST(OnlyHere_TheOthersSeeTheGunWithoutHisSight) {
    for (const int who : {0, 1}) {
        Pack g(3);
        const Soul gun = g.lying(who, kGun), sight = g.own(who, kSight), magazine = g.lying(who, kMagazine);
        g.joins(who, sight, gun);
        g.his_alone(who, sight, "his sight is on it");
        CHECK(g.place(gun).kind == Place::Kind::Hand && g.world(2).pictures(gun) == 1);
        g.joins(who, magazine, gun);
        g.order("and a magazine is in it");
        CHECK(g.place(magazine).kind == Place::Kind::Part);
        g.world(who).release(1);
        g.order("it lies there");
        CHECK(g.place(gun).kind == Place::Kind::Free);
        CHECK_EQ(g.joined(who, gun), size_t(3));
        CHECK_EQ(g.joined(2, gun), size_t(2));
        REQUIRE(g.grab(who, gun, 1));
        g.step(0.4);
        REQUIRE(g.world(who).store(1, 2));
        g.order("in his holster");
        CHECK(g.place(gun).kind == Place::Kind::Slot);
        CHECK_EQ(g.joined(who, gun), size_t(3));
    }
}

TEST(OnlyHere_HisSightStaysWithHimWhenSomebodyTakesTheGun) {
    enum class From { Floor, Hand, Holster };
    for (const int who : {0, 1})
        for (const From from : {From::Floor, From::Hand, From::Holster}) {
            Pack g(3);
            const Soul gun = g.lying(who, kGun), sight = g.own(who, kSight), magazine = g.lying(who, kMagazine);
            g.joins(who, sight, gun);
            g.joins(who, magazine, gun);
            if (from == From::Holster) REQUIRE(g.world(who).store(1, 2));
            if (from == From::Floor) g.world(who).release(1);
            g.order("he has it");
            if (from == From::Floor) REQUIRE(g.grab(2, gun));
            else REQUIRE(g.reach(2, gun));
            REQUIRE(g.until(3, [&] { return g.holds(2, gun); }));
            g.his_alone(who, sight, "somebody else has the gun");
            CHECK_EQ(int(g.owner(gun)), 2);
            CHECK_EQ(int(g.owner(magazine)), 2);
            CHECK_EQ(g.joined(2, gun), size_t(2));
            CHECK_EQ(g.joined(who, sight), size_t(1));
            CHECK(!g.world(who).find_soul(sight)->inside && g.world(who).find_soul(sight)->slot < 0);
            // And it goes onto the gun again when he gets that back.
            g.world(2).release(0);
            g.order("the gun lies there");
            g.joins(who, sight, gun);
            g.his_alone(who, sight, "it is on the gun again");
        }
}

TEST(OnlyHere_WhatHangsOnHisGunIsNotSeenWithoutIt) {
    // A magazine of the game, a sight of the game, a gun that only he has.
    for (const int who : {0, 1}) {
        Pack g(3);
        const Soul gun = g.own(who, kGun), magazine = g.lying(who, kMagazine), sight = g.lying(who, kSight);
        g.joins(who, magazine, gun);
        g.joins(who, sight, gun);
        g.order("both are on it");
        CHECK(!g.known(magazine) && !g.known(sight) && g.world(2).pictures(magazine) == 0);
        CHECK_EQ(g.joined(who, gun), size_t(3));
        g.world(who).release(1);
        g.order("it lies there");
        CHECK(!g.known(magazine));
        // Out of it they are as they were.
        for (int left = 2; left > 0; left--) {
            g.take(who, gun);
            REQUIRE(g.world(who).split(0));  // the one or the other
            g.step(0.4);
            g.world(who).release(0);
            g.order("something is taken off");
        }
        for (Soul s : {magazine, sight}) CHECK(g.known(s) && g.world(2).pictures(s) == 1);
        g.his_alone(who, gun, "with nothing on it");
        REQUIRE(g.grab(2, magazine));
        g.order("somebody else has the magazine");
        CHECK(g.holds(2, magazine));
    }
}

TEST(OnlyHere_ARoundIsToldAsTheOneThatIsMostLikeIt) {
    // The gun is of the game, and he loads rounds out of his pack, one after the other: for the others it is one and the same gun all the while, with something in it.
    Pack g(2);
    const Soul gun = g.lying(1, kGun);
    g.take(1, gun, 1);
    g.order("he has a gun");
    const EntityId id = g.entity(gun);
    for (int shot = 0; shot < 6; shot++) {
        const Soul round = g.own(1, kRound);
        while (g.world(1).fire(1)) g.step(0.1);  // whatever is in there
        g.take(1, round);
        REQUIRE(g.world(1).load(0, g.thing(1, gun)));
        for (int i = 0; i < 40; i++) {
            g.one();
            CHECK_MSG(g.entity(gun) == id && g.world(0).pictures(gun) == 1, "round %d, %d frames later: the others do not see the gun", shot, i);
        }
    }
    CHECK_EQ(g.world(0).pictures(gun), 1);
    // Who takes it gets it with a round of the game in it, and he himself has his own again when he gets it back as it was.
    const Soul his = g.world(1).find_soul(gun)->rounds.back();
    CHECK(g.world(1).only_mine.count(his));
    REQUIRE(g.reach(0, gun));
    REQUIRE(g.until(3, [&] { return g.holds(0, gun); }));
    g.order("somebody else has the gun");
    CHECK(g.rounds(0, gun) == 1 && g.world(0).find_soul(gun)->rounds.back() != his);
}

TEST(OnlyHere_AMagazineWithARoundThatNobodyKnows) {
    // There is nothing of the game that is of that calibre.
    Pack g(2);
    const Soul magazine = g.lying(1, kMagazine), gun = g.lying(1, kGun), round = g.own(1, kRound);
    g.world(1).nothing_like_it.insert(round);
    g.take(1, magazine, 1);
    g.take(1, round);
    REQUIRE(g.world(1).load(0, g.thing(1, magazine)));
    g.order("the round is in it");
    CHECK(!g.known(magazine) && g.world(0).pictures(magazine) == 0);
    CHECK(g.holds(1, magazine));
    // In a gun of the game: that is seen without it.
    g.world(1).release(1);
    g.joins(1, magazine, gun);
    g.order("in a gun");
    CHECK(g.known(gun) && !g.known(magazine) && g.world(0).pictures(gun) == 1);
    REQUIRE(g.reach(0, gun));
    REQUIRE(g.until(3, [&] { return g.holds(0, gun); }));
    g.order("somebody else gets the gun");
    CHECK(!g.known(magazine) && g.world(1).find_soul(magazine, true) != nullptr);
}

TEST(OnlyHere_InABagThatEverybodySees) {
    for (const int who : {0, 1})
        for (const bool out_of_his_hand : {false, true}) {
            Pack g(3);
            const Soul bag = g.lying(who, kBag), other = g.lying(who, kJunk), gun = g.lying(who, kGun), sight = g.own(who, kSight), box = g.own(who, kJunk);
            g.into(who, other, bag);
            g.into(who, box, bag);
            g.joins(who, sight, gun);
            g.world(who).release(1);
            g.into(who, gun, bag);
            g.order("the bag lies there with all of it");
            CHECK(g.in_it(who, box, bag) && g.in_it(who, gun, bag) && !g.known(box) && !g.known(sight));
            CHECK(g.world(2).pictures(bag) == 1);
            CHECK_EQ(g.world(2).find_soul(bag)->stored.size(), size_t(2));
            CHECK_EQ(g.joined(2, gun), size_t(1));
            if (out_of_his_hand) {
                REQUIRE(g.grab(who, bag, 1));
                g.order("he has it in his hand");
                REQUIRE(g.reach(2, bag));
                REQUIRE(g.until(3, [&] { return g.holds(2, bag); }));
            } else {
                REQUIRE(g.grab(2, bag));
            }
            g.his_alone(who, box, "somebody else has the bag");
            g.his_alone(who, sight, "somebody else has the bag");
            for (Soul s : {box, sight}) CHECK(!g.world(who).find_soul(s)->inside);
            CHECK_EQ(g.joined(who, sight), size_t(1));
            CHECK(g.in_it(2, other, bag) && g.in_it(2, gun, bag));
            // He gets the bag back, and puts it in again.
            g.world(2).release(0);
            g.order("the bag lies there");
            g.into(who, box, bag);
            g.his_alone(who, box, "it is in there again");
            CHECK(g.in_it(who, box, bag));
        }
}

TEST(OnlyHere_OutOfHisOwnBag) {
    // It has never been said to be in there: nobody is asked for it, also when somebody else takes the bag in the same moment.
    for (int wait = -3; wait < 8; wait++) {
        Pack g(2, {.way = {.latency = 0.06}});
        const Soul bag = g.lying(1, kBag), box = g.own(1, kJunk);
        g.into(1, box, bag);
        g.order("it is in there");
        const auto out = [&] { REQUIRE(g.world(1).take_from_bag(0, g.thing(1, bag))); };
        const auto taken = [&] { REQUIRE(g.grab(0, bag)); };
        wait < 0 ? taken() : out();
        for (int i = 0; i < std::abs(wait); i++) g.one();
        if (wait < 0 && !g.in_it(1, box, bag)) continue;  // the bag is his already
        wait < 0 ? out() : taken();
        g.his_alone(1, box, "out of the bag that somebody else takes");
        CHECK(g.holds(1, box) || wait < 0);
    }
}

TEST(OnlyHere_InAStackEachIsWhatItIs) {
    // One of his own lies on rounds of the game in a bag, or they on it. Somebody else gets the bag with all of the others.
    for (u64 seed = 1; seed < 9; seed++) {
        Pack g(2, {.seed = seed, .mischief = {.stacks = 1}});
        const Soul bag = g.lying(1, kBag), first = g.lying(1, kRound), own = g.own(1, kRound), last = g.lying(1, kRound);
        for (Soul s : {first, own, last}) g.into(1, s, bag);
        g.order("three rounds in the bag");
        CHECK_EQ(g.joined(1, own), size_t(3));
        CHECK_EQ(g.joined(0, first), size_t(2));
        REQUIRE(g.grab(0, bag));
        g.his_alone(1, own, "somebody else has the bag");
        CHECK(g.in_it(0, first, bag) && g.in_it(0, last, bag) && !g.in_it(1, own, bag));
    }
}

TEST(OnlyHere_AHandfulOfRounds) {
    // Three in his hand, in a holster, on the floor: and the game may take any of them for the first, also his own.
    for (int his = 0; his < 3; his++) {
        Pack g(2);
        std::vector<Soul> rounds;
        for (int i = 0; i < 3; i++) rounds.push_back(i == his ? g.own(1, kRound) : g.lying(1, kRound));
        g.take(1, rounds[0]);
        for (int i = 1; i < 3; i++) REQUIRE(g.world(1).scoop(0, g.thing(1, rounds[size_t(i)])));
        const auto all_is_well = [&](const char* when) {
            g.his_alone(1, rounds[size_t(his)], when);
            for (int i = 0; i < 3; i++)
                if (i != his) CHECK_MSG(g.world(0).pictures(rounds[size_t(i)]) == 1, "his is number %d, %s: number %d is seen %d times", his, when, i, g.world(0).pictures(rounds[size_t(i)]));
        };
        all_is_well("in his hand");
        REQUIRE(g.world(1).store(0, 2));
        g.step(1);
        CHECK_EQ(g.joined(1, rounds[0]), size_t(3));
        all_is_well("in a holster");
        REQUIRE(g.world(1).draw(0, 2));
        g.step(1);
        g.world(1).release(0);
        g.step(1);
        g.his_alone(1, rounds[size_t(his)], "he has let go of them");
    }
}

TEST(OnlyHere_InAFriendsBag) {
    // It lies there: then it is hers as soon as she has something in it, and his again when he takes it. Or he holds it open: then nothing of hers alone goes in.
    for (const bool open : {false, true}) {
        Pack g(3);
        const Soul bag = g.lying(2, kBag), box = g.own(1, kJunk), gun = g.lying(1, kGun), sight = g.own(1, kSight);
        if (open) {
            REQUIRE(g.grab(2, bag, 1));
            g.step(0.4);
            REQUIRE(g.world(2).open_bag(1));
            g.order("he holds it open");
        }
        g.joins(1, sight, gun);
        g.world(1).release(1);
        for (Soul s : {box, gun}) {
            g.take(1, s);
            g.world(1).put_in_bag(0, g.thing(1, bag));
            g.step(0.4);
            g.world(1).release(0);
        }
        g.his_alone(1, box, "at his bag");
        g.his_alone(1, sight, "at his bag");
        CHECK_EQ(int(g.owner(bag)), open ? 2 : 1);
        for (Soul s : {box, gun, sight}) CHECK(g.world(1).find_soul(s, true) && !g.world(1).find_soul(s)->inside == (open || s == sight));
        CHECK_EQ(g.known(gun), open);
        CHECK_EQ(g.world(2).pictures(gun), open ? 1 : 0);
        CHECK_EQ(g.world(2).find_soul(bag)->stored.size(), size_t(open ? 0 : 1));
        // He puts the bag away, and nothing of hers is gone with it.
        REQUIRE(open ? g.world(2).open_bag(1) : g.grab(2, bag, 1));
        g.step(0.4);
        g.world(2).release(0);
        REQUIRE(g.world(2).wear(1));
        g.his_alone(1, box, "his bag is on his back");
        g.his_alone(1, sight, "his bag is on his back");
        for (Soul s : {box, sight}) CHECK(!g.world(1).find_soul(s)->inside);
    }
}

TEST(OnlyHere_AFriendsMagazineThatSheClipsToHersIsNotHersYet) {
    // Ben holds his bag open. She takes a magazine out of it and clips it at once to one of hers; in the same moment he takes it out himself. Or nobody contests it, but it ends in that moment.
    enum class Then { HeIsFaster, SheIsCutOff, TheHostCloses, TheNextLevel };
    for (const Then then : {Then::HeIsFaster, Then::SheIsCutOff, Then::TheHostCloses, Then::TheNextLevel}) {
        int games = 0;
        for (int wait = 0; wait < 8; wait++) {
            Pack g(3, {.way = {.latency = 0.06}});
            const Soul bag = g.lying(2, kBag), magazine = g.lying(2, kMagazine), hers = g.own(1, kMagazine);
            g.into(2, magazine, bag);
            REQUIRE(g.grab(2, bag, 1));
            g.step(0.4);
            REQUIRE(g.world(2).open_bag(1));
            g.take(1, hers, 1);
            g.order("he holds it open, and she has a magazine of hers in her hand");
            REQUIRE(g.world(1).take_from_bag(0, g.thing(1, bag)));
            g.one();
            if (then == Then::HeIsFaster) {
                g.one();
                REQUIRE(g.world(2).take_from_bag(0, g.thing(2, bag)));
                for (int i = 0; i < wait; i++) g.one();
            }
            if (!g.world(1).join(0, g.thing(1, hers), false, false)) continue;
            for (int i = 0; i < wait && then != Then::HeIsFaster; i++) g.one();
            if (then == Then::SheIsCutOff) g.at(1).vanish();
            if (then == Then::TheHostCloses) g.close_the_game();
            if (then == Then::TheNextLevel) {
                g.change_scene();
                REQUIRE(g.until(30, [&] { return g.everybody_in(); }));
            }
            g.step(3);
            games++;
            CHECK_MSG(g.at_the_guests(magazine) == 1, "case %d, %d frames: his magazine is there %d times", int(then), wait, g.at_the_guests(magazine));
            CHECK_MSG(g.world(1).find_soul(hers, true) != nullptr, "case %d, %d frames: she has not got hers any more", int(then), wait);
        }
        CHECK(games > 4);
    }
}

TEST(OnlyHere_ClippedToHisAndPutAwayWhileNothingGetsThrough) {
    // He takes a magazine that lies there, clips it to one out of his pack and puts both away. The host goes on before he has had an answer.
    enum class To { Hand, Holster, Stash, Bag };
    for (const To to : {To::Hand, To::Holster, To::Stash, To::Bag})
        for (const bool friends_leads : {false, true}) {
            Pack g(3);
            const Soul bag = to == To::Bag ? g.lying(1, kBag) : 0;
            if (bag) {
                g.take(1, bag);
                REQUIRE(g.world(1).wear(0));
                g.order("the bag is on his back");
            }
            const Soul hers = g.lying(0, kMagazine), his = g.own(1, kMagazine);
            g.step(1);
            g.outage(1, 3);
            REQUIRE(g.grab(1, his, 0) && g.grab(1, hers, 1));
            for (int i = 0; i < 5; i++) g.one();
            const int part = friends_leads ? 0 : 1, held = 1 - part;
            REQUIRE(g.world(1).join(part, g.thing(1, friends_leads ? hers : his), false, false));
            for (int i = 0; i < 5; i++) g.one();
            if (to == To::Holster) REQUIRE(g.world(1).store(held, 2));
            if (to == To::Stash) REQUIRE(g.world(1).put_in_stash(held));
            if (to == To::Bag) REQUIRE(g.world(1).put_in_bag(held, g.thing(1, bag)));
            for (int i = 0; i < 5; i++) g.one();
            g.change_scene();
            REQUIRE(g.until(30, [&] { return g.everybody_in(); }));
            g.step(2);
            CHECK_MSG(g.on_him(1, his), "case %d, %s leads: he has not got his any more", int(to), friends_leads ? "hers" : "his");
        }
}

TEST(OnlyHere_HisRoundLiesInHisBagAsBefore) {
    // On it lies one of a friend's, and that is none of his when the host goes on. It comes out, and his own stays in there.
    int stacked = 0;
    for (u64 seed = 1; seed < 9; seed++) {
        Pack g(2, {.seed = seed, .mischief = {.stacks = 1}});
        const Soul bag = g.lying(1, kBag), his = g.own(1, kRound);
        g.into(1, his, bag);
        g.take(1, bag);
        REQUIRE(g.world(1).wear(0));
        g.order("it is in the bag on his back");
        const Soul hers = g.lying(0, kRound);
        g.outage(1, 3);
        REQUIRE(g.grab(1, hers, 0));
        for (int i = 0; i < 5; i++) g.one();
        REQUIRE(g.world(1).put_in_bag(0, g.thing(1, bag)));
        for (int i = 0; i < 5; i++) g.one();
        stacked += g.joined(1, his) == 2;
        g.change_scene();
        REQUIRE(g.until(30, [&] { return g.everybody_in(); }));
        g.step(2);
        CHECK_MSG(g.in_it(1, his, bag), "seed %d: his round has come out of his bag", int(seed));
    }
    CHECK(stacked > 0);
}

TEST(OnlyHere_ALostClaimTakesNothingOfHis) {
    // Both grip something else in the moment in which his own thing comes into being: out of what it has come nobody says.
    int lost = 0;
    for (int wait = 0; wait < 6; wait++) {
        Pack g(2, {.way = {.latency = 0.05}});
        const Soul gun = g.lying(0, kGun);
        REQUIRE(g.grab(0, gun) && g.grab(1, gun));
        for (int i = 0; i < wait; i++) g.one();
        g.world(1).toggle_laser(g.thing(1, gun));
        const Soul box = g.own(1, kJunk);
        g.his_alone(1, box, "the gun is the other one's");
        lost += g.owner(gun) == 0;
    }
    CHECK(lost > 0);
}

TEST(OnlyHere_HisGunComesBackOutOfABagThatSomebodyElseGets) {
    // The gun is of the game and the sight on it is not. Both reach for the bag in one moment, and he is too late: he keeps the gun as he has built it.
    for (const bool refuses : {false, true}) {
        Pack g(3);
        const Soul bag = g.lying(0, kBag), gun = g.lying(1, kGun), sight = g.own(1, kSight);
        g.joins(1, sight, gun);
        g.order("he has the gun in his hand");
        g.world(1).mischief.refuses_to_split = refuses ? 1 : 0;
        REQUIRE(g.grab(2, bag, 1));
        g.one();
        REQUIRE(g.world(1).put_in_bag(1, g.thing(1, bag)));
        g.step(1);
        g.world(1).mischief.refuses_to_split = 0;
        g.his_alone(1, sight, "somebody else has the bag");
        CHECK(g.holds(2, bag));
        CHECK_MSG(g.known(gun) && int(g.owner(gun)) == 1, "the gun is not his any more");
        CHECK_EQ(g.joined(1, gun), size_t(2));
        CHECK_EQ(g.world(0).pictures(gun), 1);
    }
}

TEST(OnlyHere_TheCardInHisOwnBagStaysInTheLevel) {
    // The bag is one that only she has, so nobody else sees it, wherever it lies. The way out hangs on what is in it.
    for (const bool vanishes : {false, true}) {
        Pack g(3);
        const Soul bag = g.own(1, kBag), card = g.lying(0, kCard), other = g.lying(0, kJunk);
        g.into(1, card, bag);
        g.into(1, other, bag);
        g.order("the card is in her bag");
        CHECK(!g.known(bag) && !g.known(other));
        REQUIRE(g.known(card) && g.place(card).kind == Place::Kind::Kept);
        // It is said once.
        const u32 before = g.host().registry->find(g.entity(card))->id;
        g.step(3);
        CHECK_EQ(g.host().registry->find(g.entity(card))->id, before);
        if (vanishes) {
            g.at(1).vanish();
        } else {
            REQUIRE(g.until(2, [&] { return g.at(1).say_goodbye(); }));
            g.at(1).leave();
        }
        g.order("she is gone");
        const Object* o = g.world(0).find_soul(card);
        REQUIRE(o != nullptr);
        CHECK_MSG(o->stand == Object::Stand::Live && !o->inside && g.place(card).kind == Place::Kind::Free, "%s", g.world(0).describe(o->id).c_str());
    }
}

TEST(OnlyHere_WhoIsOutLeavesHisCardsWhereverTheyAre) {
    // They are in a bag of his, on his back or on the floor; and if that is out of his pack nobody else sees it there.
    for (const int who : {0, 1})
        for (const bool pack : {false, true})
            for (const bool worn : {true, false}) {
                Pack g(3);
                const Soul bag = pack ? g.own(who, kBag) : g.lying(who, kBag), card = g.lying(who, kCard);
                g.into(who, card, bag);
                if (worn) {
                    g.take(who, bag);
                    REQUIRE(g.world(who).wear(0));
                }
                g.order("the card is in the bag");
                g.at(who).core->drop_everything();
                g.at(who).core->leave_cards();
                g.step(2);
                const Object* lies = g.world(2).find_soul(card);
                REQUIRE_MSG(lies != nullptr, "%d has died, pack %d, on his back %d: nobody else finds the card", who, int(pack), int(worn));
                CHECK(g.grab(2, lies->inside ? g.world(2).find(lies->inside)->soul : card));
            }
}

TEST(OnlyHere_WhatAnEnemyOfHersHolds) {
    // Out of the pack of the host, and came with him. A guest sees that he has something in his hand, and which; and when it lies there he can take it. As soon as she has it in her hand it is hers again.
    for (const int who_takes_it : {0, 1}) {
        Pack g(3, {}, 1);
        const Soul gun = g.own(0, kGun);
        const Thing t = g.thing(0, gun);
        g.his_alone(0, gun, "nobody has it");
        g.world(0).enemy_takes(t, g.enemies.front());
        REQUIRE(g.host().core->with_enemy(t, g.enemies.front(), Place::Kind::EnemyHand, 1, {}));
        g.order("an enemy has it");
        REQUIRE(g.known(gun));
        CHECK(g.place(gun).kind == Place::Kind::EnemyHand && g.world(1).pictures(gun) == 1);
        g.host().core->let_go(t);
        g.world(0).enemy_drops(t);
        g.order("he has dropped it");
        CHECK(g.known(gun) && g.world(1).pictures(gun) == 1);
        REQUIRE(g.grab(who_takes_it, gun));
        g.order("somebody has it");
        if (who_takes_it == 0) g.his_alone(0, gun, "she has it in her hand");
        else CHECK(g.holds(1, gun) && g.owner(gun) == 1 && g.world(0).pictures(gun) == 1);
        g.world(who_takes_it).release(0);
        g.order("and lets go of it");
        if (who_takes_it == 0) g.his_alone(0, gun, "it lies there");
        // An enemy who picks up what is hers does not make it everybody's: she would lose it.
        if (who_takes_it != 0) continue;
        g.world(0).enemy_takes(t, g.enemies.front());
        REQUIRE(g.host().core->with_enemy(t, g.enemies.front(), Place::Kind::EnemyHand, 1, {}));
        g.his_alone(0, gun, "an enemy has picked it up");
    }
}

TEST(OnlyHere_ALevelLaterHeStillHasIt) {
    for (const int who : {0, 1}) {
        Pack g(2);
        const Soul gun = g.lying(who, kGun), sight = g.own(who, kSight), other = g.own(who, kJunk), bag = g.lying(who, kBag), box = g.own(who, kJunk);
        g.into(who, box, bag);
        g.take(who, bag);
        REQUIRE(g.world(who).wear(0));
        g.joins(who, sight, gun);
        g.take(who, other);
        g.order("on the way");
        g.change_scene();
        REQUIRE(g.until(20, [&] { return g.everybody_in(); }));
        g.his_alone(who, sight, "in the next level");
        g.his_alone(who, other, "in the next level");
        CHECK(g.holds(who, gun) && g.holds(who, other));
        CHECK_EQ(g.joined(who, gun), size_t(2));
        CHECK(g.known(gun) && g.in_it(who, box, bag));
    }
}

TEST(OnlyHere_TheGameDoesNotLetThemApart) {
    // For a while: until then it hangs on the gun that the other one has got.
    for (const int who : {0, 1}) {
        Pack g(2);
        const Soul gun = g.lying(who, kGun), sight = g.own(who, kSight);
        g.joins(who, sight, gun);
        g.world(who).release(1);
        g.order("the gun lies there");
        g.world(who).mischief.refuses_to_split = 1;
        REQUIRE(g.grab(1 - who, gun));
        g.step(1);
        REQUIRE(g.world(who).find_soul(sight) != nullptr);
        g.world(who).mischief.refuses_to_split = 0;
        g.his_alone(who, sight, "it has let go of it");
        CHECK_EQ(g.joined(who, sight), size_t(1));
        CHECK(g.holds(1 - who, gun));
    }
}

TEST(OnlyHere_ItEndsBeforeTheGameHasLetThemApart) {
    // Somebody takes the gun out of his hand, and the game does not take his sight off it. Then the level ends, or he is cut off, or the host closes her game.
    enum class Then { TheNextLevel, HeIsCutOff, TheHostCloses };
    for (const Then then : {Then::TheNextLevel, Then::HeIsCutOff, Then::TheHostCloses}) {
        int games = 0;
        for (int wait = 0; wait < 5; wait++) {
            Pack g(3);
            const Soul gun = g.lying(1, kGun), sight = g.own(1, kSight);
            g.joins(1, sight, gun);
            g.order("he has the gun in his hand");
            g.world(1).mischief.refuses_to_split = 1;
            REQUIRE(g.reach(2, gun));
            const auto hangs = [&] { return g.joined(1, sight) == 2 && g.world(1).find_soul(sight)->stand != Object::Stand::Live; };
            REQUIRE(g.until(3, hangs));
            for (int i = 0; i < wait; i++) g.one();
            if (!hangs()) continue;
            games++;
            if (then == Then::TheNextLevel) {
                g.change_scene();
                bool free = false;  // before the level has ended for him: then it lies there as if he had dropped it
                while (!g.everybody_in() && g.ok()) {
                    g.one();
                    free |= g.world(1).find_soul(sight, true) && !g.on_him(1, sight);
                }
                if (free) continue;
            } else if (then == Then::HeIsCutOff) {
                g.at(1).vanish();
            } else {
                g.close_the_game();
            }
            g.step(3);
            const Object* o = g.world(1).find_soul(sight);
            CHECK_MSG(o && o->stand == Object::Stand::Live && !o->doomed && g.on_him(1, sight), "case %d, %d frames: his sight is %s", int(then), wait, o ? g.world(1).describe(o->id).c_str() : "gone");
        }
        CHECK(games > 0);
    }
}

TEST(OnlyHere_NorInABag) {
    // The gun with his sight is in a bag that somebody else gets, and for a while the game does not take the two apart.
    for (const int who : {0, 1}) {
        Pack g(2);
        const Soul bag = g.lying(who, kBag), gun = g.lying(who, kGun), sight = g.own(who, kSight);
        g.joins(who, sight, gun);
        g.world(who).release(1);
        g.into(who, gun, bag);
        g.order("both are in the bag");
        g.world(who).mischief.refuses_to_split = 1;
        REQUIRE(g.grab(1 - who, bag));
        g.step(1);
        CHECK(g.world(who).find_soul(sight) != nullptr && !g.in_it(who, sight, bag));
        g.world(who).mischief.refuses_to_split = 0;
        g.his_alone(who, sight, "it has let go of it");
        CHECK_EQ(g.joined(who, sight), size_t(1));
        // While she has it in her hand he sees a picture of the bag. When it lies there it is a bag again, with the gun in it.
        g.world(1 - who).release(0);
        g.his_alone(who, sight, "the bag lies there");
        for (int i = 0; i < 2; i++) {
            const Object *in = g.world(i).find_soul(gun), *of = g.world(i).find_soul(bag);
            CHECK_MSG(in && of && in->inside == of->id && !g.world(i).find_soul(sight) == (i != who), "%d: the gun is not in the bag as it should be", i);
        }
    }
}

TEST(OnlyHere_BornWhileTheSceneGoes) {
    // The host goes on in the moment in which she has asked for something else, and nobody has answered yet.
    for (int wait = 0; wait < 6; wait++) {
        Pack g(2, {.way = {.latency = 0.08}});
        const Soul gun = g.lying(0, kGun);
        g.change_scene();
        for (int i = 0; i < wait; i++) g.one();
        if (!g.at(1).playing() || !g.grab(1, gun)) continue;
        g.one();
        g.world(1).toggle_laser(g.thing(1, gun));
        const Soul box = g.own(1, kJunk);
        g.one();
        g.world(1).release(0);
        g.world(1).grab(0, g.thing(1, box));
        REQUIRE(g.until(20, [&] { return g.everybody_in(); }));
        CHECK_MSG(g.world(1).find_soul(box, true) != nullptr, "%d frames after that: it has stayed behind", wait);
    }
}

TEST(OnlyHere_WhoGoesTakesItAlong) {
    // He leaves the level as one does, or his network is gone, or the host ends it: his gun and his bag may stay there, by the rules for all things, but not what only he can have.
    enum class Goes { Leaves, IsCutOff, TheHostEndsIt };
    for (const Goes goes : {Goes::Leaves, Goes::IsCutOff, Goes::TheHostEndsIt}) {
        Pack g(2);
        const Soul gun = g.lying(1, kGun), sight = g.own(1, kSight), bag = g.lying(1, kBag), box = g.own(1, kJunk), other = g.own(1, kGun);
        g.into(1, box, bag);
        g.joins(1, sight, gun);
        REQUIRE(g.world(1).store(1, 2));
        g.take(1, bag, 1);
        g.take(1, other, 0);
        g.order("all of it is on him");
        if (goes == Goes::Leaves) {
            REQUIRE(g.until(2, [&] { return g.at(1).say_goodbye(); }));
            g.at(1).leave();
        } else if (goes == Goes::IsCutOff) {
            g.at(1).vanish();
        } else {
            g.host().core->session_ended(true);
            g.host().registry.reset();
        }
        g.step(3);
        for (Soul s : {sight, box, other}) {
            const Object* o = g.world(1).find_soul(s);
            REQUIRE_MSG(o != nullptr, "case %d: #%u is gone", int(goes), s);
            CHECK_MSG(o->stand == Object::Stand::Live && !o->doomed, "case %d: %s", int(goes), g.world(1).describe(o->id).c_str());
            CHECK_EQ(g.world(0).pictures(s), 0);
        }
    }
}

TEST(OnlyHere_WhoLeavesTheLevelHasItWithHim) {
    // By the button. What the others know of he leaves here, out of his hands and holsters. What only he can have goes with him, wherever on him it is.
    for (const bool refuses : {false, true}) {
        Pack g(2);
        const Soul in_hand = g.own(1, kGun), magazine = g.lying(1, kMagazine), rifle = g.lying(1, kGun), sight = g.own(1, kSight), bag = g.lying(1, kBag), box = g.own(1, kJunk), held_bag = g.lying(1, kBag),
                   in_held_bag = g.own(1, kJunk);
        g.into(1, box, bag);
        g.take(1, bag);
        REQUIRE(g.world(1).wear(0));
        g.into(1, in_held_bag, held_bag);
        g.joins(1, sight, rifle);
        REQUIRE(g.world(1).store(1, 2));
        g.joins(1, magazine, in_hand);
        g.take(1, held_bag, 0);
        g.order("all of it is on him");
        for (Soul s : {in_hand, sight, box, in_held_bag}) REQUIRE(g.on_him(1, s));
        g.world(1).mischief.refuses_to_split = refuses ? 1 : 0;
        REQUIRE(g.until(4, [&] { return g.at(1).say_goodbye(); }));
        g.at(1).leave();
        g.step(1);
        g.world(1).mischief.refuses_to_split = 0;
        for (int i = 0; i < 5; i++) g.one(), g.at(1).core->late(g.now);  // his game goes on without the others
        const char* names[] = {"the gun in his hand", "the sight on his rifle", "what is in the bag on his back", "what is in the bag in his hand"};
        int i = 0;
        for (Soul s : {in_hand, sight, box, in_held_bag}) {
            CHECK_MSG(g.on_him(1, s), "refuses %d: %s is not on him any more: %s", int(refuses), names[i], g.world(1).find_soul(s) ? g.world(1).describe(g.world(1).find_soul(s)->id).c_str() : "gone");
            i++;
        }
        CHECK_EQ(g.joined(1, in_hand), size_t(2));
        for (Soul s : {rifle, held_bag}) CHECK_MSG(g.world(0).find_soul(s, true) != nullptr, "the host has not got #%u", s);
    }
}

TEST(OnlyHere_BothHaveThePack) {
    // As with one who has it and one who has not: what each has out of it he has for himself.
    Pack g(2);
    const Soul hers = g.own(0, kGun), his = g.own(1, kGun);
    g.take(0, hers);
    g.take(1, his);
    g.his_alone(0, hers, "each has one");
    g.his_alone(1, his, "each has one");
    for (int i : {0, 1}) g.world(i).release(0);
    g.his_alone(0, hers, "each lets go of it");
    g.his_alone(1, his, "each lets go of it");
}

}  // namespace coop::items
