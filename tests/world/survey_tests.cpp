// Finding, naming and comparing what stands in the level.
#include "game/world/survey.hpp"

#include <algorithm>
#include <random>
#include <set>

#include "made_up.hpp"
#include "testing.hpp"

using namespace world_test;

namespace {

Survey built(u32 seed, int rooms = 14) {
    MadeUp level;
    level.build(seed, rooms, false);
    return level.survey();
}

/// As the others read it.
Survey sent(const Survey& s, std::vector<int>* order = nullptr) {
    std::vector<u8> bytes;
    std::vector<int> o;
    write_list(s, bytes, o);
    Survey out;
    CHECK(read_list(bytes, out));
    if (order) *order = o;
    return out;
}

bool same_names(const std::vector<Key>& a, const std::vector<Key>& b) { return a == b; }

int count(const Survey& s, Class c) {
    return int(std::count_if(s.things.begin(), s.things.end(), [&](const Found& f) { return f.cls == c; }));
}

/// Of every matched pair the two must be the same thing: same class, same place.
void check_pairs(const Survey& mine, const Survey& list, const Comparison& c, float reach = 0.31f) {
    for (size_t i = 0; i < c.mine.size(); i++) {
        if (c.mine[i] < 0) continue;
        const Found &a = mine.things[size_t(c.mine[i])], &b = list.things[i];
        CHECK_EQ(c.theirs[size_t(c.mine[i])], int(i));
        CHECK(a.cls == b.cls);
        CHECK_MSG(distance(a.at, b.at) <= reach, "%s %d is %.2f m away", rules_of(a.cls).name, int(i), double(distance(a.at, b.at)));
    }
}

}  // namespace

TEST(World_TableIsSound) {
    for (int c = 0; c < kClasses; c++) CHECK(rules_of(Class(c)).name != nullptr);
    CHECK_EQ(rules_of(Class::Door).values.size(), size_t(2));
    CHECK_EQ(rules_of(Class(200)).values.size(), size_t(0));
    CHECK(part_key(5, 0) != part_key(5, 1));
    CHECK(part_key(5, 1) != part_key(6, 1));
    CHECK(part_key(5, 0) != 5);
}

TEST(World_ListComesBackAsItWasSent) {
    const Survey s = built(3);
    std::vector<int> order;
    const Survey back = sent(s, &order);
    REQUIRE(back.things.size() == s.things.size());
    REQUIRE(back.roots.size() == s.roots.size());
    for (size_t i = 0; i < back.things.size(); i++) {
        const Found &a = s.things[size_t(order[i])], &b = back.things[i];
        CHECK(a.cls == b.cls && a.path == b.path && a.root == b.root && a.values == b.values);
        CHECK(distance(a.at, b.at) < 0.001f);
    }
    // Once rounded it stays the same: every machine reads the same list and finds the same names.
    const Survey again = sent(back);
    for (size_t i = 0; i < again.things.size(); i++) CHECK(again.things[i].at == back.things[i].at);
    CHECK(same_names(keys_of(back), keys_of(again)));
}

TEST(World_ListOfALargeLevelIsSmall) {
    const Survey s = built(5, 200);
    std::vector<u8> bytes;
    std::vector<int> order;
    write_list(s, bytes, order);
    std::printf("    %d things, %d bytes, %.1f each\n", int(s.things.size()), int(bytes.size()), double(bytes.size()) / double(s.things.size()));
    CHECK(s.things.size() > 1500);
    CHECK(double(bytes.size()) / double(s.things.size()) < 20);
}

TEST(World_BrokenListsAreRefused) {
    std::vector<u8> bytes;
    std::vector<int> order;
    write_list(built(3, 6), bytes, order);
    Survey out;
    for (size_t n = 0; n < bytes.size(); n++) {
        CHECK(!read_list(Bytes(bytes).first(n), out));
        CHECK(out.things.empty() && out.roots.empty());
    }
    std::mt19937 r(1);
    for (int i = 0; i < 20000; i++) {
        std::vector<u8> bad = bytes;
        for (int k = 0; k < 3; k++) bad[r() % bad.size()] = u8(r());
        if (!read_list(bad, out)) continue;
        for (const Found& f : out.things) {
            CHECK(f.root < out.roots.size());
            const auto values = rules_of(f.cls).values;
            for (size_t v = 0; v < values.size(); v++) CHECK(f.values[v] <= values[v].most);
        }
        keys_of(out);
    }
}

TEST(World_NamesAreUniqueAndEqualForEqualLevels) {
    for (u32 seed = 1; seed <= 40; seed++) {
        const std::vector<Key> a = keys_of(sent(built(seed, 30))), b = keys_of(sent(built(seed, 30)));
        CHECK(same_names(a, b));
        CHECK_EQ(std::set<Key>(a.begin(), a.end()).size(), a.size());
        CHECK(std::find(a.begin(), a.end(), 0) == a.end());
    }
}

TEST(World_NamesStayWhenThingsAreDestroyedBefore) {
    // The host looks at his level after some of it is gone. What is left has the names it would have had, or the
    // list says which is which.
    Survey whole = built(9, 20), rest = whole;
    std::erase_if(rest.things, [](const Found& f) { return f.cls == Class::SoundSensor || (f.cls == Class::Bar && f.at.x > 0.05f); });
    REQUIRE(rest.things.size() < whole.things.size());
    const Survey list = sent(rest);
    const Comparison c = compare(whole, list, true);
    CHECK_EQ(c.differences, int(whole.things.size() - rest.things.size()));
    CHECK_EQ(int(c.verdict), int(Level::Repaired));
    for (int own : c.mine) CHECK(own >= 0);  // whatever he has is found
    for (size_t i = 0; i < whole.things.size(); i++) CHECK(c.theirs[i] >= 0 || whole.things[i].cls == Class::SoundSensor || whole.things[i].cls == Class::Bar);
    check_pairs(whole, list, c);
}

TEST(World_ThingsWithEqualNamesAreFoundByPlace) {
    // Eight cubes have one name. Three of them are gone at the host.
    Survey mine = built(9, 20), theirs = mine;
    int seen = 0;
    std::erase_if(theirs.things, [&](const Found& f) { return f.cls == Class::NaniteCube && (seen++ % 8) < 3; });
    REQUIRE(count(theirs, Class::NaniteCube) > 0);
    const Survey list = sent(theirs);
    const Comparison c = compare(mine, list, true);
    CHECK_EQ(c.differences, int(mine.things.size() - theirs.things.size()));
    check_pairs(mine, list, c, 0.002f);
    for (int own : c.mine) CHECK(own >= 0);
}

TEST(World_EqualLevelsAreTheSame) {
    for (u32 seed = 1; seed <= 20; seed++) {
        const Survey mine = built(seed), list = sent(mine);
        const Comparison c = compare(mine, list, true);
        CHECK_EQ(int(c.verdict), int(Level::Same));
        CHECK_EQ(c.differences, 0);
        CHECK_EQ(c.report.size(), size_t(1));
        check_pairs(mine, list, c);
    }
}

TEST(World_ThingsOutsideOfRoomsAreFoundNearTheirPlace) {
    // Not quite the same position, and across the border of a cell of the grid that makes the names.
    const Survey theirs = built(4, 20);
    std::mt19937 r(2);
    Survey mine = theirs;
    std::vector<Vec3> moved;
    for (Root& root : mine.roots) {
        moved.push_back(root.kind == Root::Kind::Room ? Vec3{} : Vec3{float(int(r() % 21) - 10) * 0.01f, 0, float(int(r() % 21) - 10) * 0.01f});
        root.at += moved.back();
    }
    for (Found& f : mine.things) f.at += moved[f.root];
    const Survey list = sent(theirs);
    CHECK(!same_names(keys_of(sent(mine)), keys_of(list)));
    const Comparison c = compare(mine, list, true);
    CHECK_EQ(int(c.verdict), int(Level::Same));
    check_pairs(mine, list, c);
}

TEST(World_SmallDifferencesAreSetRightByPlace) {
    // One prefab has other names below it (as if the hierarchy were in another state), a lamp is missing, one is
    // too many.
    Survey mine = built(6, 20);
    const Survey theirs = mine;
    for (Found& f : mine.things)
        if (mine.roots[f.root].kind == Root::Kind::Room && mine.roots[f.root].room == 3) f.path ^= 0x5555;
    const auto lamp = std::find_if(mine.things.begin(), mine.things.end(), [&](const Found& f) { return f.cls == Class::Breakable && mine.roots[f.root].kind == Root::Kind::Loose; });
    REQUIRE(lamp != mine.things.end());
    lamp->at += {50, 0, 50};
    mine.roots[lamp->root].at += {50, 0, 50};
    const Survey list = sent(theirs);
    const Comparison c = compare(mine, list, true);
    CHECK_EQ(int(c.verdict), int(Level::Repaired));
    CHECK_EQ(c.differences, 2);
    CHECK(c.report.size() == 3);
    check_pairs(mine, list, c);
}

TEST(World_AnotherLevelIsRecognised) {
    for (u32 seed = 1; seed <= 30; seed++) {
        const Comparison c = compare(built(seed, 20), sent(built(seed + 100, 20)), true);
        CHECK_EQ(int(c.verdict), int(Level::Different));
        CHECK(c.other_places > 5);
    }
    // The case that is known from the game: an extra room in the middle, everything after it has another number.
    Survey mine = built(8, 20);
    const Survey list = sent(mine);
    for (Root& r : mine.roots)
        if (r.kind == Root::Kind::Room && r.room >= 4) r.room++;
    CHECK_EQ(int(compare(mine, list, true).verdict), int(Level::Different));
    // A plain scene is the same file on both sides; whatever is different there is no reason to go home.
    CHECK_EQ(int(compare(mine, list, false).verdict), int(Level::Repaired));
}

TEST(World_OtherThingsAreNoOtherLevel) {
    // The rooms are the same. Whatever else is wrong with what we have found: the evening goes on.
    const Survey theirs = built(8, 20);
    const Survey list = sent(theirs);
    Survey nothing = theirs, elsewhere = theirs, renamed = theirs;
    nothing.things.clear();
    for (Found& f : elsewhere.things) f.at.y += 3;
    for (Found& f : renamed.things) f.path ^= 0x1234, f.at.y += 3;
    for (const Survey* mine : {&nothing, &elsewhere, &renamed}) {
        const Comparison c = compare(*mine, list, true);
        CHECK(c.verdict == Level::Repaired || c.verdict == Level::Same);
        CHECK_EQ(c.other_places, 0);
        CHECK(c.report.size() > 100 || c.differences < 100);  // each of them is in the log, up to a limit
        CHECK(c.report.size() <= 201);
    }
    CHECK(compare(renamed, list, true).differences > 100);
    // The host has found nothing at all.
    Survey empty = theirs;
    empty.things.clear();
    CHECK_EQ(int(compare(theirs, sent(empty), true).verdict), int(Level::Repaired));
}

TEST(World_OneOtherRoomIsLivedWith) {
    // A merchant's room that one of us does not have, and the halls that lead to it.
    const Survey theirs = built(8, 20);
    Survey mine = theirs;
    for (Root& r : mine.roots) {
        if (r.kind == Root::Kind::Halls) r.name ^= 1;
        if (r.kind == Root::Kind::Room && r.room == 19) r.name ^= 1;
    }
    const Comparison c = compare(mine, sent(theirs), true);
    CHECK_EQ(c.other_places, 2);
    CHECK_EQ(int(c.verdict), int(Level::Repaired));
    CHECK(std::count_if(c.report.begin(), c.report.end(), [](const std::string& s) { return s.find("another one") != std::string::npos; }) == 4);
    for (Root& r : mine.roots)
        if (r.kind == Root::Kind::Room && r.room == 7) r.at.x += 3;
    CHECK_EQ(int(compare(mine, sent(theirs), true).verdict), int(Level::Different));
}

TEST(World_ComparingIsFast) {
    const Survey mine = built(12, 220), list = sent(mine), other = sent(built(13, 220));
    const auto t0 = std::chrono::steady_clock::now();
    compare(mine, list, true);
    const auto t1 = std::chrono::steady_clock::now();
    compare(mine, other, true);
    const auto t2 = std::chrono::steady_clock::now();
    const double same = std::chrono::duration<double, std::milli>(t1 - t0).count(), differs = std::chrono::duration<double, std::milli>(t2 - t1).count();
    std::printf("    %d things: %.1f ms when equal, %.1f ms when everything differs\n", int(mine.things.size()), same, differs);
    CHECK(kSlowBuild || same < 60);
    CHECK(kSlowBuild || differs < 400);
}
