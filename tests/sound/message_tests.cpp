// What is written is read back within its stated error, damaged bytes are refused, and it is as short as docs/SOUND.md
// says.
#include "game/sound/messages.hpp"

#include <cmath>

#include "base/bytes.hpp"
#include "made_up_table.hpp"
#include "net/random.hpp"
#include "testing.hpp"

using namespace coop;
using namespace coop::sound;

namespace {

Vec3 somewhere(net::Random& r, float reach) {
    return {float(r.between(-reach, reach)), float(r.between(-reach, reach)), float(r.between(-reach, reach))};
}

Sound random_sound(net::Random& r) {
    Sound s;
    s.event = r.chance(0.05) ? made_up(kStrange + r.below(5)) : made_up(r.below(kMadeUpSounds));
    if (r.chance(0.8)) {
        s.from = rep::make_entity_id(rep::PeerId(r.below(4)), 1 + u32(r.below(r.chance(0.1) ? int(rep::kMaxEntityCounter) : 500)));
        s.part = r.chance(0.5) ? 0 : r.below(kMostParts);
    }
    if (r.chance(0.1)) s.store = u8(1 + r.below(kMostStores));
    s.at = somewhere(r, r.chance(0.05) ? 5000.0f : 60.0f);
    s.muffled = r.chance(0.3);
    if (r.chance(0.3)) s.dials.set(Dial::Intensity, float(r.unit()));
    if (r.chance(0.2)) s.dials.set(Dial::Pitch, float(r.between(-2, 1.9)));
    if (r.chance(0.1)) s.dials.set(Dial(2 + r.below(kDials - 2)), float(r.below(4)));
    if (r.chance(0.05)) s.line = std::string(size_t(1 + r.below(40)), char('a' + r.below(26))), s.urgent = r.chance(0.5);
    if (r.chance(0.3)) {
        s.clash = true;
        s.impact = {float(r.unit()), u8(r.below(3)), i8(r.below(11) - 1), r.chance(0.3) ? rep::EntityId(1 + r.below(4000)) : rep::kNoEntity};
    }
    return s;
}

void check_same(const Sound& a, const Sound& b) {
    CHECK(a.event == b.event);
    CHECK_EQ(a.from, b.from);
    CHECK_EQ(a.part, b.part);
    CHECK_MSG(std::fabs(a.at.x - b.at.x) < 0.0051f && std::fabs(a.at.y - b.at.y) < 0.0051f && std::fabs(a.at.z - b.at.z) < 0.0051f, "%f %f %f became %f %f %f",
              double(a.at.x), double(a.at.y), double(a.at.z), double(b.at.x), double(b.at.y), double(b.at.z));
    CHECK(rounded(a.at) == b.at);
    CHECK_EQ(a.store, b.store);
    CHECK_EQ(a.muffled, b.muffled);
    CHECK(a.dials == b.dials);
    CHECK(a.line == b.line);
    CHECK_EQ(a.urgent, b.urgent);
    CHECK_EQ(a.clash, b.clash);
    CHECK(std::fabs(a.impact.intensity - b.impact.intensity) <= 0.5f / 255 + 1e-6f);
    CHECK_EQ(a.impact.strength, b.impact.strength);
    CHECK_EQ(a.impact.surface, b.impact.surface);
    CHECK_EQ(a.impact.with, b.impact.with);
}

std::vector<u8> bytes_of(std::span<const Sound> s) {
    std::vector<u8> out;
    encode(made_up_table(), s, out);
    return out;
}
std::vector<u8> bytes_of(std::span<const News> n) {
    std::vector<u8> out;
    encode(made_up_table(), n, out);
    return out;
}

}  // namespace

TEST(Messages_DialsAreRoundedOnce) {
    Dials d;
    CHECK(!d.any());
    for (Dial k : {Dial::DoorState, Dial::OutIn, Dial::ValidInvalid, Dial::OnOff, Dial::FadeOut})
        for (int v = 0; v <= 3; v++) {
            d.set(k, float(v));
            CHECK_EQ(d[k], float(v));  // these are names of something: exact
        }
    for (float v = 0; v <= 1; v += 0.01f) {
        d.set(Dial::Intensity, v);
        CHECK(std::fabs(d[Dial::Intensity] - v) <= 0.5f / 128 + 1e-6f);
        const Dials once = d;
        d.set(Dial::Intensity, d[Dial::Intensity]);
        CHECK(d == once);
        d.set(Dial::Pitch, v * 3.9f - 2);
        CHECK(std::fabs(d[Dial::Pitch] - (v * 3.9f - 2)) <= 0.5f / 64 + 1e-6f);
    }
    d.set(Dial::Intensity, 1);
    CHECK_EQ(d[Dial::Intensity], 1.0f);
    d.set(Dial::Pitch, 0);
    CHECK_EQ(d[Dial::Pitch], 0.0f);
    // Beyond the ends, and what is no number.
    d.set(Dial::Intensity, 40);
    CHECK_IN_RANGE(d[Dial::Intensity], 1.9f, 2.0f);
    d.set(Dial::Intensity, -1);
    CHECK_EQ(d[Dial::Intensity], 0.0f);
    d.set(Dial::Pitch, std::nanf(""));
    CHECK_EQ(d[Dial::Pitch], -2.0f);
    d.set(Dial::Pitch, INFINITY);
    CHECK_IN_RANGE(d[Dial::Pitch], 1.9f, 2.0f);
}

TEST(Messages_DialsAreKnownByTheNamesOfFmod) {
    for (int d = 0; d < kDials; d++) CHECK_EQ(dial_named(name_of(Dial(d))), d);
    CHECK_EQ(dial_named("Stop_Allow_Fadeout"), int(Dial::FadeOut));
    CHECK_EQ(dial_named("TailClass"), -1);
    CHECK_EQ(dial_named(""), -1);
}

TEST(Messages_SoundsComeBack) {
    net::Random r(11);
    std::vector<Sound> in, out;
    size_t bytes = 0, sounds = 0;
    for (int round = 0; round < 3000; round++) {
        in.clear();
        const int n = r.below(8);
        for (int i = 0; i < n; i++) in.push_back(random_sound(r));
        const auto b = bytes_of(in);
        bytes += b.size();
        sounds += in.size();
        REQUIRE(decode(made_up_table(), b, out));
        REQUIRE(out.size() == in.size());
        for (size_t i = 0; i < in.size(); i++) check_same(in[i], out[i]);
        const auto again = bytes_of(out);
        CHECK(again == b);
    }
    std::printf("    %.1f bytes for one of these\n", double(bytes) / double(sounds));
}

TEST(Messages_NewsComesBack) {
    net::Random r(12);
    std::vector<News> in, out;
    for (int round = 0; round < 3000; round++) {
        in.clear();
        const int n = r.below(6);
        for (int i = 0; i < n; i++) {
            News& w = in.emplace_back();
            w.number = u32(r.below(r.chance(0.1) ? 1 << 30 : 300));
            w.what = News::What(r.below(4));
            if (w.what == News::What::Goes) w.sound = random_sound(r);
            if (w.what == News::What::Turned) {
                w.sound.dials.set(Dial::Intensity, float(r.unit()));
                if (r.chance(0.5)) w.sound.dials.set(Dial::DoorState, float(r.below(4)));
            }
        }
        const auto b = bytes_of(in);
        REQUIRE(decode(made_up_table(), b, out));
        REQUIRE(out.size() == in.size());
        for (size_t i = 0; i < in.size(); i++) {
            CHECK_EQ(in[i].number, out[i].number);
            CHECK(in[i].what == out[i].what);
            check_same(in[i].sound, out[i].sound);
        }
    }
}

TEST(Messages_AreShort) {
    // One shot of an automatic gun: the trigger, the bolt back and forth, all from one thing.
    std::vector<Sound> shot(3);
    for (int i = 0; i < 3; i++) {
        shot[size_t(i)].event = made_up(kBolt);
        shot[size_t(i)].from = rep::make_entity_id(2, 180);
        shot[size_t(i)].at = {21.4f + 0.05f * float(i), 1.3f, -38.2f};
    }
    const size_t one = bytes_of(std::span<const Sound>(shot).first(1)).size(), three = bytes_of(shot).size();
    CHECK_MSG(one <= 12, "%d bytes for one", int(one));
    CHECK_MSG((three - one) / 2 <= 6, "%d bytes for each further one", int((three - one) / 2));

    Sound grip;
    grip.event = made_up(kGrip);
    grip.from = rep::make_entity_id(2, 1);
    grip.part = 16;
    grip.at = {21.4f, 1.3f, -38.2f};
    grip.dials.set(Dial::Intensity, 0.4f);
    Sound clack;
    clack.event = made_up(kClack);
    clack.from = rep::make_entity_id(1, 90);
    clack.at = {21.4f, 0, -38.2f};
    clack.clash = clack.muffled = true;
    clack.impact = {0.3f, 0, 4, rep::kNoEntity};
    std::printf("    a click %d, each further one %d, a grip %d, a collision %d bytes\n", int(one), int((three - one) / 2),
                int(bytes_of({&grip, 1}).size()), int(bytes_of({&clack, 1}).size()));
    CHECK(bytes_of({&grip, 1}).size() <= 15);
    CHECK(bytes_of({&clack, 1}).size() <= 15);
}

TEST(Messages_DamagedOnesAreRefusedOrHarmless) {
    net::Random r(13);
    std::vector<Sound> sounds, out;
    std::vector<News> news_out;
    int refused = 0, read = 0;
    for (int round = 0; round < 4000; round++) {
        sounds.clear();
        for (int i = 0; i < 4; i++) sounds.push_back(random_sound(r));
        std::vector<u8> b = bytes_of(sounds);
        for (size_t cut = 0; cut + 1 < b.size(); cut += 1 + size_t(r.below(5))) {
            const Bytes part = Bytes(b).first(cut);
            CHECK(!decode(made_up_table(), part, out));
        }
        for (int k = 0; k < 3; k++) b[size_t(r.below(int(b.size())))] = u8(r.below(256));
        if (!decode(made_up_table(), b, out)) {
            refused++;
            continue;
        }
        read++;
        for (const Sound& s : out) {
            CHECK(finite(s.at));
            CHECK(s.part >= 0 && s.part < kMostParts);
            CHECK(s.impact.surface >= -1 && s.impact.surface <= 14);
            CHECK(s.line.size() <= kLongestLine);
            for (int d = 0; d < kDials; d++) CHECK(std::isfinite(s.dials[Dial(d)]));
        }
    }
    for (int round = 0; round < 20000; round++) {
        std::vector<u8> b(size_t(r.below(60)));
        for (u8& x : b) x = u8(r.below(256));
        decode(made_up_table(), b, out);
        decode(made_up_table(), b, news_out);
        CHECK(out.size() <= kMostSounds && news_out.size() <= kMostSounds);
    }
    std::printf("    of %d damaged ones %d were refused\n", refused + read, refused);
}

TEST(Messages_ASoundOfAnotherTable) {
    // The sender knows a sound more than this machine: it comes out without an event, and the rest is right.
    std::vector<Sound> in(2), out;
    in[0].event = made_up(kTear);
    in[1].event = made_up(kGrip);
    std::vector<u8> b;
    encode(made_up_table(), in, b);
    const Table small{std::span<const Row>(kMadeUp).first(5)};
    REQUIRE(decode(small, b, out));
    CHECK(!out[0].event);
    CHECK(out[1].event == made_up(kGrip));
}

TEST(Messages_NoMoreThanFitIntoOneEvent) {
    std::vector<Sound> many(kMostSounds + 20), out;
    for (Sound& s : many) s.event = made_up(kGrip);
    REQUIRE(decode(made_up_table(), bytes_of(many), out));
    CHECK_EQ(out.size(), kMostSounds);
    Sound far;
    far.event = made_up(kGrip);
    far.at = {1e30f, std::nanf(""), -INFINITY};
    REQUIRE(decode(made_up_table(), bytes_of({&far, 1}), out));
    CHECK(finite(out[0].at));
}
