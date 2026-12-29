// A player who is hurt or dies is heard to cry: how often, by whom, and never two things out of one mouth.
#include <cmath>

#include "script_port.hpp"

using namespace coop;
using namespace coop::sound;

namespace {

constexpr rep::EntityId kMyBody = 11, kHisBody = 21, kHerBody = 31;
constexpr int kHead = 3;

struct Room : Desk {
    explicit Room(rep::PeerId me = 0) : Desk(me) {
        port.owners = {{kMyBody, me}, {kHisBody, rep::PeerId(2)}, {kHerBody, rep::PeerId(3)}};
        port.shown = {{kMyBody, {0, 1.6f, 0}}, {kHisBody, {6, 1.6f, 0}}, {kHerBody, {6, 1.6f, 0.1f}}};
    }
    std::vector<Sound> told() {
        late();
        const auto all = port.sounds_sent();
        port.sent.clear();
        return all;
    }
    /// What his machine sends when he cries.
    Sound his(const char* line, bool dying, rep::EntityId from = kHisBody) const {
        Sound s = sound(kVoice, port.shown.at(from));
        s.from = from;
        s.part = kHead;
        s.muffled = true;
        s.line = line;
        s.urgent = dying;
        return s;
    }
    std::vector<std::string> sounds() {
        std::vector<std::string> lines;
        for (Voice v : port.sounding()) lines.push_back(port.voice(v).sound.line);
        return lines;
    }
};

}  // namespace

TEST(Cries_AsOftenAsAFigureOfTheGame) {
    // Less than three of his hundred he bears, but they add up.
    Cries some;
    CHECK(!some.hurt(2, 10));
    CHECK(!some.hurt(0.9f, 10.1));
    CHECK(some.hurt(0.2f, 10.2));
    CHECK(!Cries{}.hurt(0, 10));
    CHECK(!Cries{}.hurt(-50, 10));
    CHECK(!Cries{}.hurt(std::nanf(""), 10));

    // A load of shot that arrives in four frames is one cry.
    Cries shot;
    int cries = 0;
    for (int frame = 0; frame < 4; frame++) cries += shot.hurt(25, 20 + frame * kFrame);
    CHECK_EQ(cries, 1);

    // He is hurt all the time, by a beam or by a machine pistol: about one a second, never two close together.
    for (const float lost : {0.7f, 20.0f}) {
        Cries beam;
        double last = 0, shortest = 100, longest = 0;
        int n = 0;
        for (double t = 100; t < 400; t += kFrame) {
            if (!beam.hurt(lost, t)) continue;
            if (n++ > 0) shortest = std::min(shortest, t - last), longest = std::max(longest, t - last);
            last = t;
        }
        CHECK_MSG(n > 220 && n < 330, "%d cries in five minutes", n);
        CHECK_MSG(shortest >= 0.6 && longest <= 1.6 + 5 * kFrame && longest - shortest > 0.6, "%.2f to %.2f s between two", shortest, longest);
    }
}

TEST(Cries_TheOthersHearMineAndIDoNot) {
    Room r;
    const Vec3 head{0.1f, 1.7f, 0.2f};
    r.core.cry(kMyBody, kHead, head, false);
    CHECK(r.port.sounding().empty());
    auto told = r.told();
    REQUIRE(told.size() == 1);
    CHECK(told[0].event == made_up(kVoice) && told[0].from == kMyBody && told[0].part == kHead);
    CHECK(distance(told[0].at, head) < 0.01f);
    CHECK(told[0].muffled && !told[0].urgent && told[0].line == "ow_1");
    CHECK(r.port.sent.empty());

    // Hurt, and dead in the next frame: he is told of both, although it is the same event from the same mouth.
    r.now += kFrame;
    r.core.cry(kMyBody, kHead, head, false);
    CHECK_EQ(r.told().size(), size_t(1));
    r.now += kFrame;
    r.core.cry(kMyBody, kHead, head, true);
    told = r.told();
    REQUIRE(told.size() == 1);
    CHECK(told[0].urgent && told[0].line == "dies_3");
    CHECK_EQ(r.core.counts().cried, 3u);
    CHECK(r.port.voices.empty());

    // While he loads, and in a game that has no voice for it.
    r.port.here[0] = false;
    r.core.cry(kMyBody, kHead, head, true);
    r.port.here[0] = true;
    r.port.speechless = true;
    r.core.cry(kMyBody, kHead, head, true);
    CHECK(r.told().empty());
    CHECK_EQ(r.core.counts().cried, 3u);
}

TEST(Cries_OneMouthSaysOneThing) {
    Room r;
    const auto hears = [&](const Sound& s, rep::PeerId from = 2) {
        r.tells(from, {s}, r.port.time - 0.1);
        r.run(0.1);
    };
    hears(r.his("ow_1", false));
    REQUIRE(r.sounds() == std::vector<std::string>{"ow_1"});
    const Voice first = r.port.sounding()[0];
    CHECK(r.port.voice(first).at == r.port.shown[kHisBody]);
    // He goes on as he falls back, and is still crying when he is hit again.
    r.port.shown[kHisBody] = {7, 1.2f, 0};
    hears(r.his("ow_2", false));
    CHECK(r.sounds() == std::vector<std::string>{"ow_1"});
    CHECK((r.port.voice(first).at == Vec3{7, 1.2f, 0}));
    // Somebody else has a mouth of her own.
    hears(r.his("ow_3", false, kHerBody), 3);
    CHECK_EQ(r.sounds().size(), size_t(2));
    // His death ends what he was saying.
    r.port.shown.erase(kHisBody);
    Sound dies = r.his("dies_4", true, kHerBody);
    dies.from = kHisBody;
    dies.at = {7, 1.2f, 0};
    hears(dies);
    CHECK((r.sounds() == std::vector<std::string>{"ow_3", "dies_4"}));
    CHECK(r.port.voice(first).stopped && r.port.voice(first).forgotten);
    CHECK(distance(r.port.voice(r.port.sounding()[1]).at, {7, 1.2f, 0}) < 0.01f);  // where he fell
    // And when it is over the next one is heard again.
    for (Voice v : r.port.sounding()) r.port.voice(v).over = true;
    hears(r.his("ow_5", false, kHerBody), 3);
    CHECK(r.sounds() == std::vector<std::string>{"ow_5"});
}

TEST(Cries_TwoWhoStandTogetherAreHurtAtOnce) {
    // A grenade between them. It is one event of the game, at one place and at one time: by what they say it is told apart.
    Room r;
    r.tells(2, {r.his("ow_1", false)}, r.port.time - 0.1);
    r.tells(3, {r.his("ow_2", false, kHerBody)}, r.port.time - 0.1);
    r.run(0.1);
    CHECK((r.sounds() == std::vector<std::string>{"ow_1", "ow_2"}));
    CHECK_EQ(r.core.counts().twice, 0u);
}
