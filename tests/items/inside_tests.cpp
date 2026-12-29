// Where something lies in a bag, out of the save text of the game.
#include <string>

#include "game/items/inside.hpp"
#include "testing.hpp"

using namespace coop;
using namespace coop::items;

namespace {

/// A magazine with a round in it, as it stands in the text of what it is in.
const std::string kMagazine =
    R"({"Objects":[{"ItemDef":"extref://footlong.base/M1911A1_7rd_Magazine","Transform":{"Position":[0.0,0.0,0.0],"Rotation":[0.0,0.0,0.0,1.0]},"InstanceSeed":199432970,)"
    R"("Components":[{"Id":"Magazine","State":{"LoadedRounds":[{"ItemDef":"extref://footlong.base/Round_45ACP","Fired":false}],"ConnectedCompoundMagazineIndices":[],"Version":0}}]}],)"
    R"("Affixments":[],"GridSize":[1,1],"Version":0})";

std::string stored(const std::string& what, int x, int y, int across, int up) {
    return R"({"contents":)" + what + R"(,"rectMin":[)" + std::to_string(x) + "," + std::to_string(y) + R"(],"rectSize":[)" + std::to_string(across) + "," + std::to_string(up) +
           R"(],"position":[-0.069,-0.138,3.186259E-11],"rotation":[0.0,0.7071068,0.0,0.7071068]})";
}
std::string pocket(const std::string& name, const std::string& items) {
    return R"({"Id":")" + name + R"(","State":{"gridSize":[3,5],"items":[)" + items + R"(],"Version":0}})";
}
std::string bag(const std::string& pockets) {
    return R"({"Objects":[{"ItemDef":"extref://footlong.base/Item/SosigBackpack_Tesr","Transform":{"Position":[0.0,0.0,0.0],"Rotation":[0.0,0.0,0.0,1.0]},"InstanceSeed":-1543501226,"Components":[)" +
           pockets + R"(]}],"Affixments":[],"GridSize":[5,8],"Version":0})";
}
Payload saved(const std::string& text) {
    Payload p;
    p.text = text;
    return p;
}

}  // namespace

TEST(Inside_WhatLiesInWhichPocket) {
    const std::string text = bag(pocket("grid0", stored(kMagazine, 0, 0, 1, 1) + "," + stored(kMagazine, 1, 2, 2, 3)) + "," + pocket("grid1", "") + "," + pocket("grid5", stored(kMagazine, 2, 1, 1, 1)));
    const std::vector<ghost::Lies> lies = what_lies_in(saved(text));
    REQUIRE(lies.size() == 3);
    CHECK(lies[0] == (ghost::Lies{"grid0", 0, 0, 1, 1}));
    CHECK(lies[1] == (ghost::Lies{"grid0", 1, 2, 2, 3}));
    CHECK(lies[2] == (ghost::Lies{"grid5", 2, 1, 1, 1}));
}

/// A pouch in a backpack has pockets of the same names.
TEST(Inside_NotWhatLiesInWhatLiesThere) {
    const std::string pouch = bag(pocket("grid0", stored(kMagazine, 2, 2, 1, 1)));
    const std::vector<ghost::Lies> lies = what_lies_in(saved(bag(pocket("grid0", stored(pouch, 0, 1, 2, 2)))));
    REQUIRE(lies.size() == 1);
    CHECK(lies[0] == (ghost::Lies{"grid0", 0, 1, 2, 2}));
}

TEST(Inside_NoMoreThanABagCanHave) {
    std::string many = stored("{}", 0, 0, 1, 1);
    for (int i = 0; i < 1000; i++) many += "," + stored("{}", 0, 0, 1, 1);
    CHECK_EQ(what_lies_in(saved(bag(pocket("grid0", many)))).size(), size_t(256));
}

TEST(Inside_NothingWithoutABag) {
    CHECK(what_lies_in({}).empty());
    CHECK(what_lies_in(saved(kMagazine)).empty());
    Payload plain;
    plain.plain = true;
    CHECK(what_lies_in(plain).empty());
}

/// It comes from another machine: whatever is wrong with it, it ends, and nothing is believed.
TEST(Inside_DamagedTexts) {
    const std::string text = bag(pocket("grid0", stored(kMagazine, 0, 0, 1, 1)) + "," + pocket("grid\\\"1", stored(kMagazine, 1, 1, 1, 1)));
    REQUIRE(what_lies_in(saved(text)).size() == 2);
    int believed = 0;
    for (size_t n = 0; n < text.size(); n++) believed += !what_lies_in(saved(text.substr(0, n))).empty();
    CHECK_EQ(believed, 0);
    for (size_t at = 0; at < text.size(); at++)
        for (const char c : {'"', '{', '}', '[', ']', ',', ':', '\\', '-', '9', 'x', '\0'}) {
            std::string other = text;
            other[at] = c;
            CHECK(what_lies_in(saved(other)).size() <= 200);
        }
    CHECK(what_lies_in(saved(std::string(100000, '['))).empty());
}

TEST(Inside_HangsInTheAir) {
    Payload p;
    CHECK(!hangs(p));
    p.extras = {{0, What::BagOpen, 0, 1}, {1, What::BagHangs, 0, 1}};
    CHECK(!hangs(p));  // that is something that lies on it
    p.extras.push_back({0, What::BagHangs, 0, 1});
    CHECK(hangs(p));
}

// ---- what is in there, and what has changed

namespace {

std::string at_an_angle(std::string text, const std::string& quat) {
    const std::string from = R"("rotation":[0.0,0.7071068,0.0,0.7071068]})";
    return text.replace(text.rfind(from), from.size(), R"("rotation":[)" + quat + "]}");
}
BagText pieces(const std::string& text) {
    BagText all;
    CHECK(take_to_pieces(text, all));
    return all;
}

}  // namespace

TEST(Inside_TakenToPieces) {
    const std::string two = kMagazine.substr(0, kMagazine.size()), pouch = bag(pocket("grid0", stored(kMagazine, 2, 2, 1, 1) + "," + stored(kMagazine, 0, 0, 1, 1)));
    const std::string text = bag(pocket("grid0", stored(kMagazine, 0, 0, 1, 1) + "," + stored(pouch, 1, 2, 2, 3)) + "," + pocket("grid1", "") + "," + pocket("grid5", stored(two, 2, 1, 1, 1)));
    const BagText all = pieces(text);
    REQUIRE(all.things.size() == 3);
    CHECK(all.rest == bag(pocket("grid0", "") + "," + pocket("grid1", "") + "," + pocket("grid5", "")));
    CHECK(all.things[0].text == kMagazine && all.things[1].text == pouch && all.things[2].text == two);
    CHECK(all.things[0].number == 0 && all.things[1].number == 0 && all.things[2].number == 2);
    CHECK(all.things[1].pocket == "grid0" && all.things[2].pocket == "grid5");
    CHECK(all.things[1].at == (ghost::Lies{"", 1, 2, 2, 3}));
    CHECK(distance(all.things[1].pose.p, {-0.069f, -0.138f, 0}) < 1e-5f && std::fabs(all.things[1].pose.q.y - 0.7071068f) < 1e-5f);
    // Numbered as the text has them: the bag itself is 0, and what is in the pouch comes behind that.
    CHECK(all.things[0].first == 1 && all.things[0].count == 1);
    CHECK(all.things[1].first == 2 && all.things[1].count == 3);
    CHECK(all.things[2].first == 5 && all.things[2].count == 1);
}

TEST(Inside_WhatIsTheSame) {
    const std::string here = stored(kMagazine, 1, 2, 2, 3);
    std::string noise = kMagazine, fired = kMagazine, elsewhere = here;
    noise.replace(noise.find("[0.0,0.0,0.0]"), 13, "[1.5E-06,0.0,-2E-05]");
    fired.replace(fired.find("false"), 5, "true");
    const auto one = [](const std::string& item) { return bag(pocket("grid0", item)); };
    const auto same = [&](const std::string& a, const std::string& b, std::vector<Extra> of_a = {}, std::vector<Extra> of_b = {}) {
        const std::string x = one(a), y = one(b);
        const BagText p = pieces(x), q = pieces(y);
        return same_thing(p.things[0], of_a, q.things[0], of_b);
    };
    CHECK(same(here, here));
    CHECK(same(here, stored(noise, 1, 2, 2, 3)));
    CHECK(!same(here, stored(fired, 1, 2, 2, 3)));
    CHECK(!same(here, stored(kMagazine, 1, 1, 2, 3)));
    CHECK(!same(here, stored(kMagazine, 1, 2, 3, 2)));
    // Where exactly the picture of it was counts for nothing, but which way round it lies does.
    elsewhere.replace(elsewhere.find("-0.069"), 6, "+0.500");
    elsewhere.replace(elsewhere.find("+0.500"), 6, "-0.500");
    CHECK(same(here, elsewhere));
    CHECK(same(here, at_an_angle(here, "0.05,0.7,0.0,0.71")));
    CHECK(!same(here, at_an_angle(here, "0.0,-0.7071068,0.0,0.7071068")));
    // What the format forgets of it, and of it alone.
    CHECK(!same(here, here, {{1, What::Laser, 0, 1}}, {}));
    CHECK(same(here, here, {{1, What::Laser, 0, 1}}, {{1, What::Laser, 0, 1}}));
    CHECK(same(here, here, {{0, What::BagOpen, 0, 1}}, {{0, What::BagHangs, 0, 1}, {2, What::Laser, 0, 1}}));
}

/// A gun with a sight on it, as it is written down in a bag and out of it. Where the first of them is and how large the game would make it in a grid does not count; what they are, how they are joined, and where one is beside
/// the other does.
TEST(Inside_TheSameGroupOutOfTheBag) {
    const auto gun = [](const char* first, const char* turned, const char* sight, const char* fired, const char* joined, const char* grid) {
        return std::string(R"({"Objects":[{"ItemDef":"extref://footlong.base/CoachGun12g","Transform":{"Position":[)") + first + R"(],"Rotation":[)" + turned + R"(]},"InstanceSeed":7,"Components":[{"Id":"Main","State":{"Fired":)" + fired +
               R"(,"PosNrm":0.25,"Version":0}}]},{"ItemDef":"extref://footlong.base/Reflex_H510C","Transform":{"Position":[)" + sight + R"(],"Rotation":[)" + turned + R"(]},"InstanceSeed":9,"Components":[]}],"Affixments":[{"ObjectIndices":[)" + joined +
               R"(],"IsMultiGrab":false}],"GridSize":[)" + grid + R"(],"Version":0})";
    };
    const std::string in_it = gun("0.0,0.0296,-0.0156", "0.0,0.0,0.0,1.0", "0.0,0.0796,0.0844", "false", "0,1", "0,0"), out = gun("0.0,0.0,0.0", "0.0,0.0,0.0,1.0", "0.0,0.05,0.1", "false", "1,0", "4,2");
    CHECK(same_group(in_it, out) && same_group(out, in_it) && !same_text(in_it, out));
    // Turned as a whole: a quarter around the upright.
    CHECK(same_group(gun("0.0,0.0,0.0", "0.0,0.7071068,0.0,0.7071068", "0.1,0.05,0.0", "false", "0,1", "4,2"), out));
    CHECK(!same_group(gun("0.0,0.0,0.0", "0.0,0.0,0.0,1.0", "0.0,0.05,0.12", "false", "0,1", "4,2"), out));  // the sight is on another place
    CHECK(!same_group(gun("0.0,0.0,0.0", "0.0,0.0,0.0,1.0", "0.0,0.05,0.1", "true", "0,1", "4,2"), out));
    CHECK(!same_group(gun("0.0,0.0,0.0", "0.0,0.0,0.0,1.0", "0.0,0.05,0.1", "false", "0,2", "4,2"), out));
    CHECK(!same_group(kMagazine, out) && !same_group("", "") && !same_group(out, out.substr(0, 200)));
    CHECK(same_group(kMagazine, kMagazine));
}

TEST(Inside_DamagedPieces) {
    const std::string text = bag(pocket("grid0", stored(kMagazine, 0, 0, 1, 1)) + "," + pocket("grid1", stored(kMagazine, 1, 1, 1, 1)));
    BagText all;
    REQUIRE(take_to_pieces(text, all) && all.things.size() == 2);
    for (size_t n = 0; n < text.size(); n++) CHECK_MSG(!take_to_pieces(text.substr(0, n), all) && all.things.empty() && all.rest.empty(), "believed after %d letters", int(n));
    for (size_t at = 0; at < text.size(); at++)
        for (const char c : {'"', '{', '}', '[', ']', ',', ':', '\\', '-', '9', 'x', '\0'}) {
            std::string other = text;
            other[at] = c;
            if (take_to_pieces(other, all))
                for (const Lying& one : all.things) CHECK(finite(one.pose) && one.at.x >= 0 && one.at.x + one.at.across <= 64 && one.at.y >= 0 && one.at.y + one.at.up <= 64);
        }
    CHECK(!take_to_pieces(std::string(100000, '['), all));
    CHECK(!take_to_pieces(kMagazine, all));
    CHECK(!take_to_pieces("", all));
    std::string many = stored(kMagazine, 0, 0, 1, 1);
    for (int i = 0; i < 300; i++) many += "," + stored(kMagazine, 0, 0, 1, 1);
    CHECK(!take_to_pieces(bag(pocket("grid0", many)), all));
}
