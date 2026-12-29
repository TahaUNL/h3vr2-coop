// How a thing is built elsewhere: everything comes back, it is small, and an object that has not changed is recognised as
// the same although it is never written down twice in quite the same way.
#include <cmath>
#include <cstdio>

#include "base/math.hpp"
#include "game/items/payload.hpp"
#include "net/random.hpp"
#include "testing.hpp"

using namespace coop;
using namespace coop::items;
using net::Random;

namespace {

// ---- save texts as the game writes them

std::string real(double v) {
    std::string s = testing::format("%.9g", v);
    if (s.find_first_of(".eEn") == s.npos) s += ".0";
    for (char& c : s)
        if (c == 'e') c = 'E';
    return s;
}

struct Pen {
    Random& r;
    double noise = 0;  // of every number that is not whole
    std::string n(double v) { return real(v + (noise ? r.between(-noise, noise) : 0)); }
    std::string vec3(double x, double y, double z) { return "[" + n(x) + "," + n(y) + "," + n(z) + "]"; }
    std::string object(const std::string& def, double y, int seed, const std::string& components) {
        return R"({"ItemDef":"extref://footlong.base/)" + def + R"(","Transform":{"Position":)" + vec3(0.01, y, -0.2) + R"(,"Rotation":[)" + n(0) + "," + n(0) + "," +
               n(0) + "," + n(1) + R"(]},"InstanceSeed":)" + std::to_string(seed) + R"(,"Components":[)" + components + "]}";
    }
    std::string state(const std::string& id, const std::string& fields) { return R"({"Id":")" + id + R"(","State":{)" + fields + R"(,"Version":0}})"; }
    std::string whole(const std::string& objects, const std::string& joined) {
        return R"({"Objects":[)" + objects + R"(],"Affixments":[)" + joined + R"(],"GridSize":[3,8],"Version":0})";
    }

    std::string round(bool fired) { return whole(object("Items/Rounds/Round_545x39", 0, 1234567, state("Main", fired ? R"("Fired":true)" : R"("Fired":false)")), ""); }
    std::string magazine_state(int rounds, int tracer) {
        std::string s = R"("LoadedRounds":[)";
        for (int i = 0; i < rounds; i++)
            s += std::string(i ? "," : "") + R"({"ItemDef":"extref://footlong.base/Items/Rounds/Round_556x45_)" + (i == tracer ? "Tracer" : "Ball") + R"(","Fired":false})";
        return state("Main", s + R"(],"ConnectedCompoundMagazineIndices":null)");
    }
    std::string magazine(int rounds, int tracer = -1) { return whole(object("Items/Magazines/Mag_Carbine_30", 0, -99887766, magazine_state(rounds, tracer)), ""); }
    std::string gun(int rounds, double bolt = 0, double hinge = 0) {
        const std::string action =
            R"("Barrels":[{"Chamber":{"LoadedRound":"extref://footlong.base/Items/Rounds/Round_556x45_Ball","Fired":false}}],"Bolts":[{"PosNrm":)" + n(bolt) +
            R"(,"VelNrm":0.0,"AccelNrm":0.0,"RoundsOnBreeches":[""],"RoundsOnBreechesFired":[false]}],"FCG":{"SelectorPosNrm":[)" + n(0.5) + R"(],"TriggerPosNrm":)" + n(0) +
            R"(,"HammerPosNrm":)" + n(1) + R"(,"DisconnectorPosNrm":0.0,"AutoSearPosNrm":0.0,"OpenBoltSearPosNrm":0.0,"SearPosNrm":0.0,"SearDisconnectorPosNrm":0.0,)" +
            R"("StrikerDisconnected":false,"DoubleActionHammerDisconnected":false,"HammerCanFire":false,"MaxReachedHammerPos":)" + n(1) + "}";
        std::string all = object("Items/Firearms/Carbine", 0, 4711,
                                 state("Main", action) + "," + state("StockId", R"("collapsingPosition":)" + n(0.33)) + "," + state("Cover", R"("PosNrm":)" + n(1)) + "," +
                                     state("Hinge", R"("Locked":true,"Angle":)" + n(hinge)) + "," +
                                     state("Well", R"("MagazineObjectIndex":1,"CompoundGroupIndex":-1,"CompoundMagazineIndex":-1)") + "," +
                                     state("RailTop", R"("AttachedObjects":[{"ObjectIndex":2,"MountIndex":0,"AttachPointIndex":0,"RailPosition":)" + n(4) +
                                                          R"(,"RailReversed":false,"ThreadedTurns":0.0}])") +
                                     "," + state("RailLeft", R"("AttachedObjects":[])"));
        all += "," + object("Items/Magazines/Mag_Carbine_30", -0.12, 815, magazine_state(rounds, 3));
        all += "," + object("Items/Attachments/Sight_Reflex", 0.08, 42,
                            state("Main", R"("ReticleIndex":2,"ColorIndex":1,"BrightnessIndex":3,"Windage":)" + n(0.1) + R"(,"Elevation":)" + n(-0.2) +
                                              R"(,"BaseZeroState":{"BaseZeroRange":100.0,"BaseZeroFirearmObjectIndex":0,"BaseZeroFirearmComponentIndex":0,"BaseZeroRound":"","Version":0})"));
        return whole(all, R"({"ObjectIndices":[0,1,2],"IsMultiGrab":false})");
    }
};

Payload saved(std::string text, std::vector<Extra> extras = {}) {
    Payload p;
    p.text = std::move(text);
    p.extras = std::move(extras);
    return p;
}
Payload plain(i32 seed, bool spent = false, std::vector<Extra> extras = {}) {
    Payload p;
    p.plain = true;
    p.seed = seed;
    p.spent = spent;
    p.extras = std::move(extras);
    return p;
}

std::vector<u8> packed(const Payload& p) {
    static PayloadCoder coder;
    std::vector<u8> out;
    REQUIRE(coder.write(p, out));
    Payload back;
    REQUIRE(coder.read(out, back));
    CHECK(back == p);
    return out;
}

std::vector<Extra> some_extras(Random& r, int count) {
    std::vector<Extra> all;
    for (int i = 0; i < count; i++) all.push_back({u8(r.below(6)), What(r.below(int(What::Last) + 1)), u8(r.below(6)), float(r.between(-10, 10))});
    return all;
}

}  // namespace

TEST(Payload_ComesBack) {
    Random r(1);
    Pen pen{r};
    for (int i = 0; i < 300; i++) {
        packed(plain(i32(r.next()), r.chance(0.5), some_extras(r, r.below(8))));
        packed(saved(pen.gun(r.below(31)), some_extras(r, r.below(20))));
    }
    packed(plain(0));
    packed(plain(INT32_MIN));
    packed(saved(""));
    packed(saved("\xC3\xBC \\\" \\\\ {}"));
}

TEST(Payload_GoodsOfAStore) {
    // Store 4, the second of its inventories, for nothing: that is a price, too. And a store that names no inventory of its.
    const auto box = [](u8 index, float price, coop::Vec3 home) {
        Payload p = saved(R"({"Objects":[{"ItemDef":"extref://footlong.base/Items/StoreBox","Components":[{"Id":"Main","State":{"contents":"extref://footlong.base/Items/Firearms/A","contentsQuantity":1,"purchased":false,"Version":0}}]}],"Affixments":[],"Version":0})");
        p.extras = {{0, What::ForSale, index, price}};
        const float at[] = {home.x, home.y, home.z, 0, 0.5f, 0, 0.8660254f};
        for (u8 i = 0; i < 7; i++) p.extras.push_back({0, What::Home, i, at[i]});
        return p;
    };
    for (const u8 index : {u8(3 << 4 | 1), u8(7 << 4 | 15), u8(0)})
        for (const float price : {0.0f, 125.0f, 100000.0f}) packed(box(index, price, {1, 2, 3}));
    const Payload one = box(1, 100, {1, 2, 3});
    CHECK(!same_state(one, box(2, 100, {1, 2, 3})) && !same_state(one, box(1, 200, {1, 2, 3})) && !same_state(one, box(1, 100, {1.1f, 2, 3})));
    CHECK(same_state(one, box(1, 100, {1.0001f, 2, 3})));
    Payload paid = one;
    paid.text.replace(paid.text.find("false"), 5, "true");
    CHECK(!same_state(one, paid));
}

TEST(Payload_IsSmall) {
    Random r(2);
    Pen pen{r};
    const size_t junk = packed(plain(-1234567890)).size(), round = packed(saved(pen.round(false))).size(), magazine = packed(saved(pen.magazine(30))).size(),
                 gun = packed(saved(pen.gun(30))).size();
    std::printf("    junk %zu bytes, a round %zu, a full magazine %zu (of %zu), a gun with a magazine and a sight %zu (of %zu)\n", junk, round, magazine, pen.magazine(30).size(), gun,
                pen.gun(30).size());
    CHECK(junk <= 8);
    CHECK(round < 110);
    CHECK(magazine < 220);
    CHECK(gun < 600);
}

TEST(Payload_WhatHasNotChangedIsTheSame) {
    Random r(3);
    Pen exact{r}, shaky{r, 2e-4};
    for (int i = 0; i < 200; i++) {
        const int rounds = r.below(31);
        CHECK(same_state(saved(exact.gun(rounds)), saved(shaky.gun(rounds))));
        CHECK(same_state(saved(shaky.gun(rounds, 0.2, 40)), saved(shaky.gun(rounds, 0.2, 40))));
    }
    // An angle in degrees rests less exactly than a position from 0 to 1.
    CHECK(same_state(saved(exact.gun(5, 0, 40)), saved(exact.gun(5, 0, 40.03))));
    CHECK(same_state(saved(R"({"a":1.0,"b":1E-05})"), saved(R"({"a":0.9999,"b":0.0})")));
    CHECK(same_state(plain(5, true, {{0, What::GoesOffAt, 0, 4000.25f}}), plain(5, true, {{0, What::GoesOffAt, 0, 4000.27f}})));
}

/// A sight that lies in a bag does not know yet to what it is zeroed, and in which order the game has joined things is chance.
TEST(Payload_WhatSleepsInABagIsTheSame) {
    const auto sight = [](const std::string& zero) { return saved(R"({"Id":"Main","State":{"ReticleIndex":1,"BaseZeroState":{)" + zero + R"(,"Version":0},"Version":0}})"); };
    const std::string known = R"("BaseZeroRange":100.0,"BaseZeroFirearmObjectIndex":0,"BaseZeroFirearmComponentIndex":0,"BaseZeroRound":"extref://footlong.base/Round_556")";
    const std::string other = R"("BaseZeroRange":300.0,"BaseZeroFirearmObjectIndex":0,"BaseZeroFirearmComponentIndex":0,"BaseZeroRound":"extref://footlong.base/Round_556")";
    const std::string unknown = R"("BaseZeroRange":0.0,"BaseZeroFirearmObjectIndex":-1,"BaseZeroFirearmComponentIndex":-1,"BaseZeroRound":"")";
    CHECK(same_state(sight(known), sight(unknown)) && same_state(sight(unknown), sight(known)));
    CHECK(!same_state(sight(known), sight(other)));
    const auto joined = [](const std::string& which) { return saved(R"({"Objects":[],"Affixments":[{"ObjectIndices":[)" + which + R"(],"IsMultiGrab":false}],"Version":0})"); };
    CHECK(same_state(joined("0,1,9,11,4"), joined("0,1,4,9,11")));
    CHECK(!same_state(joined("0,1,9,11,4"), joined("0,1,4,9,12")));
    CHECK(!same_state(joined("0,1,9"), joined("0,1,4,9,11")));
    CHECK(!same_state(joined("0,1"), joined("0,1,1")));
}

/// Where two texts begin alike the comparing begins behind that. It must come to the same as when all of it is gone through: with a number in front of them that is only nearly the same, it is.
TEST(Payload_WhereTheyBeginAlikeDoesNotMatter) {
    const std::string pieces[] = {
        R"("BaseZeroState":{"BaseZeroRange":100.0,"BaseZeroFirearmObjectIndex":0,"BaseZeroFirearmComponentIndex":0,"BaseZeroRound":"extref://footlong.base/Round_556","Version":0},)",
        R"("BaseZeroState":{"BaseZeroRange":0.0,"BaseZeroFirearmObjectIndex":-1,"BaseZeroFirearmComponentIndex":-1,"BaseZeroRound":"","Version":0},)",
        R"("Affixments":[{"ObjectIndices":[0,1,9,11,4],"IsMultiGrab":false}],)", R"("Affixments":[{"ObjectIndices":[4,1,9,11,0],"IsMultiGrab":false}],)", R"("Affixments":[{"ObjectIndices":[0,1,9],"IsMultiGrab":false}],)",
        R"("Position":[0.0,-0.1,3.186259E-11],)", R"("Position":[0.0,-0.1001,0.0],)", R"("Position":[0.0,-0.2,0.0],)", R"("Id":"a\"1.0001",)", R"("Id":"a\"1.0002",)", R"("Id":"a\\",)", R"("InstanceSeed":199432970,)", R"("InstanceSeed":199432971,)", R"("Fired":false,)", R"("Fired":true,)"};
    net::Random r(11);
    int same = 0;
    for (int i = 0; i < 20000; i++) {
        std::string a, b;
        for (int n = 1 + r.below(7); n > 0; n--) {
            const std::string& one = pieces[r.below(int(std::size(pieces)))];
            a += one;
            b += r.chance(0.8) ? one : pieces[r.below(int(std::size(pieces)))];
        }
        if (r.chance(0.1)) b = b.substr(0, size_t(r.below(int(b.size()))));
        if (r.chance(0.2)) b[size_t(r.below(int(b.size()) + 1)) % std::max<size_t>(b.size(), 1)] = "0129.-\"]},"[r.below(11)];
        const bool quick = same_text(a, b), slow = same_text("[1.0001," + a, "[1.0002," + b);
        CHECK_MSG(quick == slow, "%d and not %d:\n%s\n%s", quick, slow, a.c_str(), b.c_str());
        same += quick;
    }
    CHECK_MSG(same > 3000 && same < 18000, "%d are the same", same);
}

TEST(Payload_WhatHasChangedIsNot) {
    Random r(4);
    Pen pen{r};
    const Payload gun = saved(pen.gun(20), {{0, What::BoltCatch, 0, 0}, {1, What::Laser, 0, 1}});
    CHECK(same_state(gun, gun));
    const auto differs = [&](const char* what, Payload other) { CHECK_MSG(!same_state(gun, other) && !same_state(other, gun), "%s is not noticed", what); };
    differs("a round less", saved(pen.gun(19), gun.extras));
    CHECK(!same_state(plain(5, false, {{0, What::ThrownBy, 0, 1}}), plain(5, false, {{0, What::ThrownBy, 0, 2}})));
    differs("a bolt that is open", saved(pen.gun(20, 1), gun.extras));
    differs("a bolt that is a little open", saved(pen.gun(20, 0.01), gun.extras));
    differs("a hinge that is open", saved(pen.gun(20, 0, 3), gun.extras));
    differs("a laser that is off", saved(gun.text, {{0, What::BoltCatch, 0, 0}, {1, What::Laser, 0, 0}}));
    differs("a laser on another part", saved(gun.text, {{0, What::BoltCatch, 0, 0}, {2, What::Laser, 0, 1}}));
    differs("no laser", saved(gun.text, {{0, What::BoltCatch, 0, 0}}));
    differs("another kind of thing", plain(1));
    std::string tracer = gun.text;
    tracer.replace(tracer.find("_Ball"), 5, "_Ware");
    differs("another round", saved(tracer, gun.extras));
    std::string seed = gun.text;
    seed.replace(seed.find("4711"), 4, "4712");
    differs("another one of the same kind", saved(seed, gun.extras));
    differs("a text that goes on", saved(gun.text + " ", gun.extras));
    CHECK(!same_state(plain(1), plain(2)));
    CHECK(!same_state(plain(1, false), plain(1, true)));
    // In a name a digit is a letter.
    CHECK(!same_state(saved(R"({"Id":"Rail1.0001"})"), saved(R"({"Id":"Rail1.0002"})")));
    CHECK(!same_state(saved(R"({"Id":"a\"1.0001"})"), saved(R"({"Id":"a\"1.0002"})")));
    // A whole number is a number of something.
    CHECK(!same_state(saved(R"({"n":5000})"), saved(R"({"n":5001})")));
}

TEST(Payload_HasAnIdentity) {
    Random r(5);
    Pen pen{r};
    const Payload a = saved(pen.gun(20)), b = saved(pen.gun(19));
    CHECK(identity_of(a) != 0 && identity_of(a) == identity_of(saved(pen.gun(20))) && identity_of(a) != identity_of(b));
    CHECK(identity_of(a) != identity_of(saved(a.text, {{0, What::Laser, 0, 1}})));
    CHECK(identity_of(plain(1)) != identity_of(plain(2)) && identity_of(plain(1)) != identity_of(plain(1, true)));
    CHECK(identity_of(plain(0)) != 0);
}

TEST(Payload_NothingWithoutMeaningIsSent) {
    PayloadCoder coder;
    std::vector<u8> out = {7};
    CHECK(!coder.write(plain(1, false, {{0, What::LeverAngle, 0, NAN}}), out));
    CHECK(!coder.write(saved("{}", {{0, What::LeverAngle, 0, INFINITY}}), out));
    CHECK(!coder.write(saved(R"({"Position":["NaN",0.0,0.0]})"), out));
    CHECK(!coder.write(saved(R"({"Angle":"-Infinity"})"), out));
    CHECK_EQ(out.size(), size_t(1));
}

TEST(Payload_DamageIsHarmless) {
    Random r(6);
    Pen pen{r};
    PayloadCoder coder;
    Payload back;
    for (const Payload& p : {plain(-5, true, some_extras(r, 5)), saved(pen.gun(30), some_extras(r, 5))}) {
        const std::vector<u8> good = packed(p);
        for (size_t n = 0; n < good.size(); n++) {
            const bool taken = coder.read(Bytes(good).first(n), back);
            CHECK_MSG(!taken || !(back == p), "%zu of %zu bytes say the same as all of them", n, good.size());
        }
        for (int i = 0; i < 4000; i++) {
            std::vector<u8> bad = good;
            for (int k = 1 + r.below(4); k > 0; k--) bad[size_t(r.below(int(bad.size())))] ^= u8(1 << r.below(8));
            coder.read(bad, back);
        }
    }
    for (int i = 0; i < 20000; i++) {
        std::vector<u8> noise(size_t(r.below(40)));
        for (u8& b : noise) b = u8(r.next());
        if (!noise.empty()) noise[0] = u8(r.below(4));
        coder.read(noise, back);
        for (const Extra& e : back.extras) CHECK(std::isfinite(e.value) && e.what <= What::Last);
    }
}

TEST(Payload_EveryExtraHasAName) {
    for (int i = 0; i <= int(What::Last); i++) CHECK(std::string(name_of(What(i))) != "?");
    CHECK(std::string(name_of(What(int(What::Last) + 1))) == "?");
}
