// The decision table over all combinations, and the memory of which projectile is whose.
#include <map>

#include "game/combat/filter.hpp"
#include "net/random.hpp"
#include "testing.hpp"

using namespace coop;
using namespace coop::combat;

namespace {

constexpr int kNobody = -1;

/// The one machine that has to apply it, by the rules of docs/COOP-RULES.md. `shooter`: a player, or nobody for enemies,
/// turrets and fragments.
int decides(Thing thing, int owner, int shooter) {
    switch (thing) {
        case Thing::Scenery: case Thing::Friend: return kNobody;
        case Thing::Level: return shooter == kNobody ? 0 : shooter;  // each player changes the level himself, the host for the rest
        case Thing::Loose: return shooter == kNobody ? owner : shooter;  // what my bullet hits becomes mine
        default: return owner;
    }
}

struct Applied {
    std::array<int, 4> times{};
};

/// The same shot on every machine: who does what to the thing in the end?
Applied play(Thing thing, int owner, int shooter, int machines) {
    Applied a;
    for (int m = 0; m < machines; m++) {
        const Tag tag = shooter == kNobody ? Tag::Shared : shooter == m ? Tag::Own : Tag::Ghost;
        const bool here = thing == Thing::Scenery || owner == m;
        const u8 action = decide(thing, here, tag);
        if (action & kTell) a.times[size_t(owner)]++;
        if (action & kKeep) switch (thing) {
                case Thing::Scenery: case Thing::Friend: break;
                case Thing::Level: a.times[size_t(m)]++; break;
                case Thing::Loose: a.times[size_t(m)] += here || (action & kTake); break;  // on rails it does not move
                case Thing::Player: a.times[size_t(m)] += here; break;  // the shapes of others have nothing behind them
                // The real one is hurt; a picture sends what was done to it.
                case Thing::Enemy: case Thing::Drone: a.times[size_t(owner)]++; break;
            }
    }
    return a;
}

}  // namespace

TEST(Table_EveryHitCountsOnceWhereItIsDecided) {
    int combinations = 0;
    for (int machines = 2; machines <= 4; machines++)
        for (int shooter = kNobody; shooter < machines; shooter++)
            for (int t = 0; t < kThings; t++)
                for (int owner = 0; owner < machines; owner++) {
                    const Thing thing = Thing(t);
                    // Only players and loose things have an owner of their own.
                    if (owner != 0 && thing != Thing::Player && thing != Thing::Friend && thing != Thing::Loose) continue;
                    const int one = decides(thing, owner, shooter);
                    const Applied a = play(thing, owner, shooter, machines);
                    combinations++;
                    for (int m = 0; m < machines; m++)
                        CHECK_MSG(a.times[size_t(m)] == (m == one), "thing %d of %d, shot by %d, %d machines: applied %d times on machine %d", t, owner, shooter,
                                  machines, a.times[size_t(m)], m);
                }
    std::printf("    %d combinations\n", combinations);
}

TEST(Table_WhatIsPrivateIsHitByMyShotsAndSharedOnesOnly) {
    // In the hub every machine has its own people: here on every machine.
    for (Thing thing : {Thing::Enemy, Thing::Drone, Thing::Level}) {
        CHECK_EQ(decide(thing, true, Tag::Own), kKeep);
        CHECK_EQ(decide(thing, true, Tag::Shared), kKeep);
        CHECK_EQ(decide(thing, true, Tag::Ghost), kShow);
    }
}

TEST(Table_NothingIsHiddenButPicturesOnMe) {
    // Whatever is taken away from the game is shown by us; only what another player's picture does to me is not: his
    // machine tells me when it was a hit, and then the game shows it. With friendly fire off there is nothing to tell.
    for (int t = 0; t < kThings; t++)
        for (bool here : {true, false})
            for (Tag tag : {Tag::Own, Tag::Shared, Tag::Ghost}) {
                const u8 action = decide(Thing(t), here, tag);
                const bool nothing = here && (Thing(t) == Thing::Friend || (Thing(t) == Thing::Player && tag == Tag::Ghost));
                CHECK_EQ(bool(action & (kKeep | kShow)), !nothing);
                CHECK(!((action & kKeep) && (action & kShow)));
                if (action & (kTell | kTake)) CHECK(tag == Tag::Own && !here && Thing(t) != Thing::Friend);
            }
}

TEST(Table_WithoutASessionNothingChanges) {
    for (int t = 0; t < kThings; t++)
        for (Tag tag : {Tag::Own, Tag::Shared})
            if (Thing(t) != Thing::Friend) CHECK_EQ(decide(Thing(t), true, tag), kKeep);
}

// ---- Projectiles

TEST(Projectiles_UnknownOnesAreMine) {
    Projectiles p;
    CHECK(p.find(12345).tag == Tag::Own);
    CHECK(p.find(0).tag == Tag::Own);
    p.add(7, {Tag::Ghost, 1, 2, 300}, 0);
    CHECK(p.find(7).tag == Tag::Ghost);
    CHECK_EQ(int(p.find(7).ammo), 1);
    CHECK(p.find(8).tag == Tag::Own);
    // The same place in the game's table, used again: another version, another projectile.
    CHECK(p.find(7 | u64(1) << 32).tag == Tag::Own);
    p.clear();
    CHECK(p.find(7).tag == Tag::Own);
    CHECK_EQ(p.size(), size_t(0));
}

TEST(Projectiles_AgainstAMapOverALongFight) {
    net::Random r(5);
    Projectiles p;
    struct Known {
        double since;
        float speed;
    };
    std::map<u64, Known> all;
    std::vector<u64> flying;
    double now = 0;
    size_t most = 0;
    for (int frame = 0; frame < 72 * 400; frame++) {
        now += 1.0 / 72;
        if (r.chance(0.5)) {
            const u64 id = u64(1 + r.below(30)) << 32 | u64(r.below(4000));  // few numbers, so that they come again
            const float speed = float(r.below(1000));
            p.add(id, {Tag(r.below(3)), Item(frame), 0, speed}, now);
            all[id] = {now, speed};
            flying.push_back(id);
        }
        p.tidy(now);
        most = std::max(most, p.size());
        for (int i = 0; i < 3 && !flying.empty(); i++) {
            const u64 id = flying[size_t(r.below(int(flying.size())))];
            if (now - all[id].since < Projectiles::kLongestLife) CHECK_EQ(p.find(id).speed, all[id].speed);
        }
    }
    CHECK(most < 36 * Projectiles::kLongestLife * 1.2);
    // When nobody shoots any more it empties itself.
    for (int frame = 0; frame < 72 * 140; frame++) p.tidy(now += 1.0 / 72);
    CHECK_EQ(p.size(), size_t(0));
}

TEST(Projectiles_AWholeLoadOfBirdshotEverySecond) {
    Projectiles p;
    u64 id = 1;
    double now = 0;
    for (int second = 0; second < 200; second++) {
        const u64 first = id;
        for (int i = 0; i < 404; i++) p.add(id++, {Tag::Ghost, 0, 0, 0}, now);
        for (u64 k = first; k < id; k++) CHECK(p.find(k).tag == Tag::Ghost);
        for (int frame = 0; frame < 72; frame++) p.tidy(now += 1.0 / 72);
        // A bullet lives two minutes at most, and until then nobody forgets whose it is.
        if (second >= 120) CHECK(p.find(1 + u64(second - 119) * 404).tag == Tag::Ghost);
    }
}
