// What is written about a player is what the others read.
#include "game/bodies/fields.hpp"
#include "game/bodies/sampler.hpp"
#include "helpers.hpp"

namespace coop::bodies {

namespace {

using Buffer = std::vector<u8>;

template <class T>
Buffer bytes_of(const T& value) {
    Buffer b;
    Writer w{b};
    write(w, value);
    CHECK(w.ok());
    return b;
}

/// Reads back; every shorter version of the message must be refused and change nothing.
template <class T>
T through(const T& value, size_t* size = nullptr) {
    const Buffer b = bytes_of(value);
    if (size) *size = b.size();
    T back{};
    CHECK(read(b, back));
    for (size_t cut = 0; cut < b.size(); cut++) {
        T same = back;
        CHECK_MSG(!read(Bytes{b.data(), cut}, same), "%d of %d bytes were accepted", int(cut), int(b.size()));
    }
    Buffer longer = b;
    longer.push_back(0);
    T same = back;
    CHECK(!read(longer, same));
    return back;
}

local::Fingers any_fingers(Random& r) {
    local::Fingers f;
    for (Quat& q : f) q = r.chance(0.2) ? Quat{} : normalized(turn(any_point(r, 1), between(r, -110, 110)));
    return f;
}

local::Player somebody(Vec3 at = {}) {
    local::Player me;
    me.there = me.alive = true;
    me.rig = 1;
    me.eyes = {at + Vec3{0, 1.65f, 0}, {}};
    me.feet = at;
    me.room_floor = at.y;
    for (int h = 0; h < 2; h++) {
        me.hand[h].wrist = {at + Vec3{h ? 0.3f : -0.3f, 1.2f, 0.3f}, {}};
        me.hand[h].fingers_known = true;
    }
    return me;
}

const Sampler::Grip kEmpty[2] = {};

}  // namespace

TEST(Fields_Body) {
    Random random{1};
    size_t longest = 0;
    float worst_place = 0, worst_turn = 0, worst_height = 0, worst_yaw = 0;
    for (int i = 0; i < 5000; i++) {
        BodySample s;
        s.eyes = {any_point(random, 60), any_rotation(random)};
        s.feet = s.eyes.p.y - between(random, -1, 2.4f);
        s.room_floor = s.feet + between(random, -1.2f, 0.7f);
        s.yaw = between(random, -9, 9);
        s.cut = u8(random.below(8));
        s.life = u8(random.below(8));
        size_t size = 0;
        const BodySample back = through(s, &size);
        longest = std::max(longest, size);
        worst_place = std::max(worst_place, distance(back.eyes.p, s.eyes.p));
        worst_turn = std::max(worst_turn, small_degrees(back.eyes.q, s.eyes.q));
        worst_height = std::max({worst_height, std::fabs(back.feet - s.feet), std::fabs(back.room_floor - s.room_floor)});
        worst_yaw = std::max(worst_yaw, std::fabs(std::remainder(back.yaw - s.yaw, 2 * kPi)) * kRadToDeg);
        CHECK(back.cut == s.cut && back.life == s.life);
    }
    CHECK_MSG(worst_place < 0.0005f, "%.5f", worst_place);
    CHECK_MSG(worst_turn < 0.02f, "%.4f", worst_turn);
    CHECK_MSG(worst_height < 0.002f, "%.5f", worst_height);
    CHECK_MSG(worst_yaw < 0.05f, "%.4f", worst_yaw);
    CHECK_IN_RANGE(longest, 15, 19);
    // Out of range it goes to the nearest thing that can be said.
    BodySample fallen;
    fallen.eyes.p = {0, 100, 0};
    CHECK(std::fabs(through(fallen).feet - 97) < 0.01f);
}

TEST(Fields_Hand) {
    Random random{2};
    size_t longest_free = 0, longest_held = 0;
    for (int i = 0; i < 5000; i++) {
        HandSample s;
        s.cut = u8(random.below(8));
        const bool held = random.chance(0.5);
        if (held) s.on = rep::make_entity_id(rep::PeerId(random.below(4)), 1 + u32(random.below(1 << 20)));
        s.wrist = {any_point(random, held ? 1.0f : 60.0f), any_rotation(random)};
        size_t size = 0;
        const HandSample back = through(s, &size);
        (held ? longest_held : longest_free) = std::max(held ? longest_held : longest_free, size);
        CHECK(back.on == s.on && back.cut == s.cut && back.share == 1);
        CHECK(near(back.wrist.p, s.wrist.p, 0.0005f));
        CHECK(near(back.wrist.q, s.wrist.q, 0.02f));
    }
    CHECK_IN_RANGE(longest_free, 12, 14);
    CHECK_IN_RANGE(longest_held, 12, 17);
}

// The point of it all: seen from his eyes, a hand is where it is within a millimetre and a tenth of a degree.
TEST(Fields_HandSeenFromTheHead) {
    Random random{3};
    float worst = 0, worst_turn = 0;
    for (int i = 0; i < 5000; i++) {
        BodySample body;
        body.eyes = {any_point(random, 60), any_rotation(random)};
        HandSample hand;
        hand.wrist = body.eyes * Pose{any_point(random, 0.6f), any_rotation(random)};
        const Pose wanted = relative(body.eyes, hand.wrist), got = relative(through(body).eyes, through(hand).wrist);
        worst = std::max(worst, distance(got.p, wanted.p));
        worst_turn = std::max(worst_turn, small_degrees(got.q, wanted.q));
    }
    CHECK_MSG(worst < 0.001f, "%.5f m", worst);
    CHECK_MSG(worst_turn < 0.1f, "%.4f degrees", worst_turn);
}

TEST(Fields_Fingers) {
    Random random{4};
    float worst = 0, worst_bend = 0;
    for (int i = 0; i < 1000; i++) {
        local::Fingers f = any_fingers(random);
        const bool bends = i % 2;
        if (bends)
            for (Quat& q : f) q = turn(kX, between(random, -20, 110)) * turn(kY, between(random, -8, 8));
        size_t size = 0;
        const local::Fingers back = through(f, &size);
        CHECK_EQ(size, size_t(62));
        for (size_t k = 0; k < f.size(); k++) {
            float& most = bends ? worst_bend : worst;
            most = std::max(most, small_degrees(back[k], f[k]));
            if (f[k] == Quat{}) CHECK(near(back[k], Quat{}, 0.001f));
        }
    }
    CHECK_MSG(worst < 1.0f, "%.3f degrees", worst);
    CHECK_MSG(worst_bend < 0.7f, "%.3f degrees", worst_bend);
    CHECK(local::kFingerBones[0] == 2 && local::kFingerBones[18] == 24);
}

TEST(Fields_State) {
    for (Life life : {Life::Waiting, Life::Arriving, Life::Alive, Life::Dead, Life::Leaving}) {
        LifeState s;
        s.life = life;
        s.number = 200;
        s.deaths = 3;
        size_t size = 0;
        CHECK(through(s, &size) == s);
        CHECK_EQ(size, size_t(life == Life::Dead ? 9 : 3));
    }
    Random random{5};
    for (int i = 0; i < 1000; i++) {
        LifeState s;
        s.life = Life::Dead;
        s.exploded = u8(random.below(16));
        s.severed = u8(random.below(16));
        s.push = {any_point(random, 100), u8(random.chance(0.3) ? int(Push::kAll) : random.below(4))};
        const LifeState back = through(s);
        CHECK(back.exploded == s.exploded && back.severed == s.severed && back.push.link == s.push.link);
        const Vec3 wanted{clamp(s.push.impulse.x, -80, 80), clamp(s.push.impulse.y, -80, 80), clamp(s.push.impulse.z, -80, 80)};
        CHECK_MSG(distance(back.push.impulse, wanted) < 0.15f, "%.3f", distance(back.push.impulse, wanted));
    }
    LifeState life;
    CHECK(!read(Buffer{9, 0}, life));
    CHECK(life == LifeState{});

    Outfit outfit = local::Player::no_clothes();
    CHECK(through(outfit) == outfit);
    CHECK_EQ(bytes_of(outfit).size(), size_t(2));
    outfit[local::kHat] = 0;  // the first item of the table is an item
    outfit[local::kRightGlove] = 843;
    CHECK(through(outfit) == outfit);
    CHECK_EQ(bytes_of(outfit).size(), size_t(6));
    outfit.fill(700);
    CHECK_EQ(bytes_of(outfit).size(), size_t(20));

    for (int bits = 0; bits < 16; bits++) {
        const Condition c{bool(bits & 1), bool(bits & 2), bool(bits & 4), bool(bits & 8)};
        CHECK(through(c) == c);
    }

    for (int byte = 0; byte < 256; byte++) {
        float tall = 1.6f;
        const bool sound = byte >= 130 && byte <= 190;
        CHECK_MSG(read_tall(Buffer{u8(byte)}, tall) == sound && tall == (sound ? float(byte) / 100 : 1.6f), "%d became %.3f m", byte, tall);
        CHECK(!read_tall(Buffer{u8(byte), 0}, tall) && !read_tall(Buffer{}, tall));
        if (!sound) continue;
        Buffer b;
        Writer w{b};
        write_tall(w, tall);
        CHECK(b == Buffer{u8(byte)});
    }
    for (const float bad : {std::nanf(""), INFINITY, 0.0f, 3.0f}) {
        Buffer b;
        Writer w{b};
        write_tall(w, bad);
        float back = 0;
        CHECK(read_tall(b, back));
    }

    for (float health : {0.0f, 0.0001f, 0.3f, 0.5f, 0.999f, 1.0f, 7.0f}) {
        Buffer b;
        Writer w{b};
        write_health(w, health);
        float back = -1;
        CHECK(read_health(b, back) && b.size() == 1);
        CHECK_MSG(std::fabs(back - std::min(health, 1.0f)) < 0.0041f && (back > 0) == (health > 0), "%.4f became %.4f", health, back);
    }
}

TEST(Fields_NotANumberIsNeverSent) {
    BodySample bad;
    bad.eyes = {{std::nanf(""), 1, INFINITY}, {std::nanf(""), 0, 0, 0}};
    bad.feet = bad.room_floor = bad.yaw = std::nanf("");
    const BodySample back = through(bad);
    CHECK(finite(back.eyes) && std::isfinite(back.feet) && std::isfinite(back.room_floor) && std::isfinite(back.yaw));
    local::Fingers fingers;
    fingers[3] = {INFINITY, 0, 0, 0};
    for (const Quat& q : through(fingers)) CHECK(finite(q));
}

// ---- sampling

TEST(Sampler_CountsJumpsAndNothingElse) {
    const float dt = 1.0f / 72;
    Sampler sampler;
    local::Player me = somebody();
    double time = 0;
    const auto step = [&](float seconds = 1.0f / 72) {
        time += seconds;
        sampler.watch(me, seconds);
        return int(sampler.take(me, kEmpty, 1, time).body.cut);
    };
    const int start = step();
    for (int i = 0; i < 72; i++) me.eyes.p.z += 3 * dt, step();       // runs
    for (int i = 0; i < 72; i++) me.eyes.p.y -= 20 * dt, step();      // falls
    for (int i = 0; i < 14; i++) me.eyes.p.x += 6 / 0.2f * dt, step();  // dash: six metres in a fifth of a second
    CHECK_EQ(step(), start);
    me.eyes.p.x += 0.45f;  // he recentres his view
    CHECK_EQ(step(), start);
    me.eyes.p.z += 0.9f;  // teleport
    CHECK_EQ(step(), (start + 1) % 8);
    CHECK_EQ(step(), (start + 1) % 8);
    me.eyes.p.y -= 0.8f;
    CHECK_EQ(step(0.09f), (start + 1) % 8);  // a slow frame while he falls
    me.eyes.p.x += 3;
    CHECK_EQ(step(100), (start + 2) % 8);  // the headset was off
    me.rig = 2;
    CHECK_EQ(step(), (start + 3) % 8);
    sampler.jumped();
    CHECK_EQ(step(), (start + 4) % 8);
    // A jump between two samples counts too.
    me.eyes.p.x += 5;
    sampler.watch(me, dt);
    sampler.watch(me, dt);
    CHECK_EQ(step(), (start + 5) % 8);
}

TEST(Sampler_AHandIsOnWhatItHolds) {
    Sampler sampler;
    local::Player me = somebody();
    sampler.watch(me, 0.01f);
    Sampler::Grip grips[2] = {{}, {77, {{0, -0.05f, -0.1f}, turn(kX, 20)}}};
    Sampler::Sample s = sampler.take(me, grips, 1, 0);
    CHECK(s.hand[0].on == rep::kNoEntity && s.hand[0].wrist == me.hand[0].wrist);
    CHECK(s.hand[1].on == 77 && s.hand[1].wrist == grips[1].wrist);
    const Buffer first = bytes_of(s.hand[1]);

    // The gun is moved about; its grip trembles by what the physics leaves over. Nothing to send.
    Random random{5};
    for (int i = 1; i < 200; i++) {
        me.hand[1].wrist.p += any_point(random, 0.05f);
        grips[1].wrist.p = Vec3{0, -0.05f, -0.1f} + any_point(random, 0.0003f);
        grips[1].wrist.q = normalized(turn(kX, 20) * turn(any_point(random, 1), 0.03f));
        s = sampler.take(me, grips, 1, i * 0.028);
        CHECK(bytes_of(s.hand[1]) == first);
    }
    // He takes hold further back, slowly: everything arrives.
    for (int i = 0; i < 50; i++) {
        grips[1].wrist.p.z -= 0.0002f;
        s = sampler.take(me, grips, 1, 10 + i * 0.028);
        CHECK(distance(s.hand[1].wrist.p, grips[1].wrist.p) < 0.0007f);
    }
    // Lets go.
    grips[1] = {};
    s = sampler.take(me, grips, 1, 20);
    CHECK(s.hand[1].on == rep::kNoEntity && s.hand[1].wrist == me.hand[1].wrist);
}

TEST(Sampler_FingersOnlyWhenTheyMove) {
    Sampler sampler;
    local::Player me = somebody();
    int sent = 0;
    double time = 5, last = 0, shortest = 1;
    local::Fingers known{};
    const auto step = [&] {
        time += rep::kNetworkTick;
        const Sampler::Sample& s = sampler.take(me, kEmpty, 1, time);
        CHECK(!s.fingers_changed[1] || sent >= 0);
        if (!s.fingers_changed[0]) return;
        if (last > 0) shortest = std::min(shortest, time - last);
        last = time;
        known = s.fingers[0];
        sent++;
    };
    for (int i = 0; i < 100; i++) {
        for (Quat& q : me.hand[0].fingers) q = turn(kX, 0.2f * float(i % 2));  // trembling
        step();
    }
    CHECK_EQ(sent, 1);
    for (int i = 0; i < 36; i++) {  // a fist within a second
        for (Quat& q : me.hand[0].fingers) q = turn(kX, 2.0f * float(i));
        step();
    }
    CHECK_IN_RANGE(sent, 15, 20);
    CHECK_MSG(shortest > 0.05, "%.3f", shortest);
    for (int i = 0; i < 5; i++) step();
    CHECK_MSG(most_turned(known, me.hand[0].fingers) < 0.51f, "the fist is %.2f degrees off", most_turned(known, me.hand[0].fingers));
    const int before = sent;
    for (int i = 0; i < 100; i++) step();
    CHECK_EQ(sent, before);
    me.hand[0].fingers_known = false;
    me.hand[0].fingers.fill(turn(kY, 50));
    for (int i = 0; i < 10; i++) step();
    CHECK_EQ(sent, before);
}

TEST(Sampler_LeavesOutWhatMakesNoSense) {
    Sampler sampler;
    local::Player me = somebody({4, 0, 4});
    sampler.watch(me, 0.01f);
    const Sampler::Sample good = sampler.take(me, kEmpty, 1, 1);
    local::Player bad = me;
    bad.eyes.p.x = std::nanf("");
    bad.hand[0].wrist.q.w = INFINITY;
    bad.hand[1].wrist.p = {5, 1, 4};
    bad.hand[1].fingers[2] = {std::nanf(""), 0, 0, 1};
    sampler.watch(bad, 0.01f);
    const Sampler::Sample s = sampler.take(bad, kEmpty, 1, 2);
    CHECK(s.body.eyes == good.body.eyes && s.body.cut == good.body.cut);
    CHECK(s.hand[0].wrist == good.hand[0].wrist);
    CHECK(s.hand[1].wrist == bad.hand[1].wrist);  // the rest goes on
    CHECK(!s.fingers_changed[1]);
    sampler.watch(me, 0.01f);
    CHECK_EQ(int(sampler.take(me, kEmpty, 1, 3).body.cut), int(good.body.cut));
}

}  // namespace coop::bodies
