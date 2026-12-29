// The other side: fields that come in any order, late or never, and the moment that is shown.
#include <cmath>

#include "game/ghost/reader.hpp"
#include "pistol.hpp"

using namespace coop;
using namespace coop::ghost;
using namespace coop::ghost::test;

namespace {

constexpr double kTick = rep::kNetworkTick, kFrame = 1.0 / 72;

/// A state in which a good deal is not as in the prefab.
GhostState busy_state(const Pistol& p, Random& random) {
    GhostState s = p.rest();
    for (int part : {Pistol::kFrame, Pistol::kSlide, Pistol::kExtractor, Pistol::kPin, Pistol::kSling, Pistol::kLabel, Pistol::kSpring, Pistol::kMuzzle}) {
        PartState& state = s.parts[size_t(part)];
        if (random.chance(0.3)) continue;
        state.visible = random.chance(0.8);
        state.pose = {state.pose.p + random.vec(0.05f), normalized(state.pose.q * random.small_rotation(1))};
        if (part == Pistol::kFrame) state.mesh = number_of(p.model.meshes, 20);
        if (part == Pistol::kSpring) state.blend = random.real(0, 100);
    }
    for (int i : {0, 1, 5})
        if (random.chance(0.5)) s.rounds[size_t(i)] = {Item(10 + i), random.chance(0.5), {random.vec(0.1f), random.rotation()}};
    if (random.chance(0.8)) p.load(s, random.from(1, 30));
    s.look.laser = random.chance(0.5);
    if (!s.parts[Pistol::kLabel].visible) s.look.labels.clear();
    return s;
}

/// Equal up to what the fields round.
void check_same(const GhostState& a, const GhostState& b, const Pistol& p, const char* when) {
    for (size_t i = 0; i < a.parts.size(); i++)
        if (followed(p.model.parts[i].kind)) CHECK_MSG(!differs(a.parts[i], b.parts[i], p.model.parts[i].rest_scale, kStill), "%s: part %d", when, int(i));
    for (size_t i = 0; i < a.rounds.size(); i++)
        CHECK_MSG(a.rounds[i].type == b.rounds[i].type && a.rounds[i].fired == b.rounds[i].fired && !differs(a.rounds[i].pose, b.rounds[i].pose, kStill), "%s: round %d", when, int(i));
    CHECK_MSG(a.look == b.look, "%s: look", when);
    for (size_t s = 0; s < a.seats.size(); s++) {
        REQUIRE(a.seats[s].poses.size() == b.seats[s].poses.size());
        for (size_t i = 0; i < a.seats[s].poses.size(); i++) CHECK_MSG(!differs(a.seats[s].poses[i], b.seats[s].poses[i], kStill), "%s: seat %d", when, int(i));
    }
}

TEST(Reader_CompleteWithEverythingInAnyOrder) {
    const Pistol p;
    for (u32 seed = 0; seed < 3000; seed++) {
        Random random(seed);
        NotePad pad;
        FieldWriter writer(p.model);
        const GhostState sent = busy_state(p, random);
        writer.write(sent, 10, pad);

        struct Item {
            bool state;
            rep::FieldId field;
            std::vector<u8> bytes;
        };
        std::vector<Item> all;
        for (auto& s : pad.stream_calls) all.push_back({false, s.field, s.bytes});
        for (auto& call : pad.state_calls)
            for (auto& [f, bytes] : call)
                if (f == kLook) all.push_back({true, f, bytes});  // its seats come with it, in one operation
        for (size_t i = all.size(); i > 1; i--) std::swap(all[i - 1], all[size_t(random.below(int(i)))]);

        FieldReader reader;
        for (size_t i = 0; i < all.size(); i++) {
            CHECK_MSG(!reader.complete(), "seed %u: complete with %d of %d", seed, int(i), int(all.size()));
            if (all[i].state) {
                if (random.chance(0.5)) reader.take_state(kSeats, pad.state(kSeats));
                CHECK(reader.take_state(all[i].field, all[i].bytes));
                reader.take_state(kSeats, pad.state(kSeats));
            } else {
                CHECK(reader.take_stream(all[i].field, all[i].bytes, 10, random.chance(0.5) ? &p.model : nullptr));
            }
        }
        REQUIRE_MSG(reader.complete(), "seed %u: not complete with everything", seed);
        GhostState shown;
        Changes changes;
        reader.show({10.05, 10.05}, p.model, shown, changes);
        check_same(sent, shown, p, testing::format("seed %u", seed).c_str());
        CHECK(reader.unreadable == 0 && reader.without_seats == 0);
    }
}

/// A look overtakes the news that there is none.
TEST(Reader_KeepsALookThatComesEarly) {
    const Pistol p;
    NotePad pad;
    FieldWriter writer(p.model);
    GhostState s = p.rest();
    s.look.labels.clear();
    writer.write(s, 1, pad);
    const std::vector<u8> none = pad.streams[kMeta];
    s.look.laser = true;
    writer.write(s, 1.1, pad);
    FieldReader reader;
    reader.take_state(kLook, pad.state(kLook));
    reader.take_stream(kMeta, none, 1, &p.model);
    REQUIRE(reader.complete());
    GhostState shown;
    Changes changes;
    reader.show({1.05, 1.05}, p.model, shown, changes);
    reader.take_stream(kMeta, pad.stream(kMeta), 1.1, &p.model);
    reader.show({2, 2}, p.model, shown, changes);
    CHECK(shown.look.laser);
}

/// Somebody who comes late has heard nothing of the owner yet, and the owner does not move.
TEST(Reader_ShowsLooksWithoutAClock) {
    const Pistol p;
    NotePad pad;
    FieldWriter writer(p.model);
    FieldReader reader;
    GhostState s = p.rest(), shown;
    Changes changes;
    for (int i = 0; i < 3; i++) {
        s.look.labels[0].text = std::to_string(i);
        writer.write(s, 100 + i, pad);
        reader.take_state(kLook, pad.state(kLook));
        reader.take_state(kSeats, pad.state(kSeats));
        reader.take_stream(kMeta, pad.stream(kMeta), 100, &p.model);
        reader.show({}, p.model, shown, changes);
        CHECK(shown.look.labels[0].text == std::to_string(i));
    }
}

TEST(Reader_IgnoresWhatIsNotAboutLooks) {
    FieldReader reader;
    const std::vector<u8> bytes = {1, 2, 3};
    CHECK(!reader.take_stream(coop::game::item_stream::kPose, bytes, 1, nullptr));
    CHECK(!reader.take_state(coop::game::item_state::kPlace, bytes));
    CHECK(!reader.take_state(coop::game::item_state::kContent, bytes));
    CHECK_EQ(reader.unreadable, 0);
}

/// Damaged values are counted, but nobody waits for them for ever.
TEST(Reader_UnreadableValuesDoNotStopAnything) {
    const Pistol p;
    NotePad pad;
    FieldWriter writer(p.model);
    GhostState s = p.rest();
    p.load(s, 5);
    Pistol::slide_back(s, 0.02f);
    writer.write(s, 1, pad);
    FieldReader reader;
    for (auto& call : pad.stream_calls) {
        std::vector<u8> bytes = call.bytes;
        if (call.field == kPart + Pistol::kSlide) bytes.push_back(9);
        reader.take_stream(call.field, bytes, 1, &p.model);
    }
    std::vector<u8> look = pad.states[kLook];
    look.pop_back();
    reader.take_state(kLook, look);
    reader.take_state(kSeats, pad.state(kSeats));
    CHECK(reader.complete());
    CHECK_EQ(reader.unreadable, 2);
    GhostState shown;
    Changes changes;
    reader.show({2, 2}, p.model, shown, changes);
    CHECK(shown.parts[Pistol::kSlide] == rest_of(p.model.parts[Pistol::kSlide]));
}

// ---- time

/// Owner and viewer with an even network between them. `look`: the state at a time.
struct Film {
    const Pistol& p;
    NotePad pad;
    FieldWriter writer{p.model};
    FieldReader reader;
    GhostState shown;
    double now = 0, delay = 0.03, behind = 0.07;
    int frame = 0;
    struct Late {
        double at;
        bool state;
        rep::FieldId field;
        std::vector<u8> bytes;
        double time;
    };
    std::vector<Late> under_way;
    double newest = 0;

    explicit Film(const Pistol& pistol) : p(pistol) {}

    /// One frame of both. Returns the moment that is shown now.
    template <class F>
    double step(F&& look) {
        now = ++frame * kFrame;
        if (frame % 2 == 0) {
            pad.clear_notes();
            writer.write(look(now), now, pad);
            for (auto& s : pad.stream_calls) under_way.push_back({now + delay, false, s.field, s.bytes, s.time});
            for (auto& call : pad.state_calls)
                for (auto& [f, bytes] : call) under_way.push_back({now + delay, true, f, bytes, now});
            under_way.push_back({now + delay, false, 0, {}, now});
        }
        std::erase_if(under_way, [&](const Late& l) {
            if (l.at > now) return false;
            newest = std::max(newest, l.time);
            if (l.state) reader.take_state(l.field, l.bytes);
            else if (l.field) reader.take_stream(l.field, l.bytes, l.time, &p.model);
            return true;
        });
        Changes changes;
        reader.show({now - behind, newest}, p.model, shown, changes);
        return now - behind;
    }
};

TEST(Reader_ShowsTheMomentOfTheOwner) {
    const Pistol p;
    Film film(p);
    const auto look = [&](double t) {
        GhostState s = p.rest();
        Pistol::slide_back(s, 0.02f * float(1 - std::cos(t * 4 * kPi)));
        s.parts[Pistol::kFrame].pose.q = axis_angle({1, 0, 0}, 0.3f * float(std::sin(t * 5)));
        return s;
    };
    float mm = 0, deg = 0;
    for (int i = 0; i < 72 * 5; i++) {
        const double t = film.step(look);
        if (i < 20) continue;
        const GhostState real = look(t);
        mm = std::max(mm, distance(real.parts[Pistol::kSlide].pose.p, film.shown.parts[Pistol::kSlide].pose.p) * 1000);
        deg = std::max(deg, degrees(real.parts[Pistol::kFrame].pose.q, film.shown.parts[Pistol::kFrame].pose.q));
    }
    std::printf("    at most %.2f mm and %.2f degrees from where it was\n", mm, deg);
    CHECK(mm < 0.5f && deg < 0.3f);
}

/// A part that has lain still begins to move when it did, not a second before, and what switches does so in one frame.
TEST(Reader_NothingHappensBeforeItsTime) {
    const Pistol p;
    Film film(p);
    const double start = 2;
    const auto look = [&](double t) {
        GhostState s = p.rest();
        Pistol::slide_back(s, 0.04f * clamp01(float((t - start) / 0.1)));
        const bool after = t >= start;
        s.parts[Pistol::kPin].visible = after;
        if (after) s.parts[Pistol::kPin].pose.p.x = 0.5f;  // far from where it lay hidden
        s.parts[Pistol::kFrame].mesh = number_of(p.model.meshes, after ? 21 : 1);
        s.parts[Pistol::kSpring].visible = !after;
        s.parts[Pistol::kSpring].pose.p.x = 0.5f;
        return s;
    };
    int switched = 0;
    for (int i = 0; i < 72 * 3; i++) {
        const double t = film.step(look);
        if (!film.reader.complete()) continue;
        const float z = film.p.model.parts[Pistol::kSlide].rest.p.z - film.shown.parts[Pistol::kSlide].pose.p.z;
        const PartState& pin = film.shown.parts[Pistol::kPin];
        const bool new_mesh = film.shown.parts[Pistol::kFrame].mesh == number_of(p.model.meshes, 21);
        if (t < start - kTick) CHECK(z == 0 && !pin.visible && !new_mesh);
        if (t > start + 0.1 + kTick) CHECK(std::fabs(z - 0.04f) < 0.0002f);
        if (t > start + kTick) CHECK(pin.visible && new_mesh);
        if (pin.visible) CHECK_MSG(std::fabs(pin.pose.p.x - 0.5f) < 0.001f, "it slides in from %g", pin.pose.p.x);
        CHECK(pin.visible == new_mesh);
        const PartState& spring = film.shown.parts[Pistol::kSpring];
        CHECK(spring.visible == !new_mesh);
        if (spring.visible) CHECK_MSG(std::fabs(spring.pose.p.x - 0.5f) < 0.001f, "it goes to %g before it vanishes", spring.pose.p.x);
        switched += pin.visible;
    }
    CHECK(switched > 20);
}

/// The bolt takes a round from the magazine: there is one round all the time, never two and never none.
TEST(Reader_LooksChangeAtTheSameMomentAsStreams) {
    const Pistol p;
    Film film(p);
    film.behind = 0.0732;  // not exactly at the samples: there it is a matter of rounding
    const auto look = [&](double t) {
        const int step = int(t / 0.3);
        GhostState s = p.rest();
        p.load(s, 30 - (step + 1) / 2);
        if (step % 2) s.rounds[1] = {10, false, {{0, 0.05f, 0}, {}}};
        return s;
    };
    const auto rounds = [](const GhostState& s) { return int(s.look.stacks[0].shells.size()) + (s.rounds[1].type != kNoItem); };
    for (int i = 0; i < 72 * 6; i++) {
        const double t = film.step(look);
        if (!film.reader.complete()) continue;
        const int expected = rounds(look(std::max(t, 0.0))), earlier = rounds(look(std::max(t - 2 * kTick, 0.0)));
        const int n = rounds(film.shown);
        CHECK_MSG(n == expected || n == earlier, "%d rounds at %.3f, not %d", n, t, expected);
    }
}

TEST(Reader_SwingingPartsMoveEvenly) {
    const Pistol p;
    Film film(p);
    const float speed = 0.8f * 9;  // radians per second at the most
    const auto look = [&](double t) {
        GhostState s = p.rest();
        s.parts[Pistol::kSling].pose.q = axis_angle({1, 0, 0}, 0.8f * float(std::sin(t * 9)));
        return s;
    };
    Quat before;
    float widest = 0;
    for (int i = 0; i < 72 * 6; i++) {
        film.step(look);
        const Quat q = film.shown.parts.empty() ? Quat{} : film.shown.parts[Pistol::kSling].pose.q;
        if (i > 72) CHECK_MSG(degrees(before, q) <= speed * kRadToDeg * float(kFrame) * 1.2f, "it jumps %.1f degrees", degrees(before, q));
        widest = std::max(widest, degrees({}, q));
        before = q;
    }
    CHECK(widest > 35);
}

}  // namespace
