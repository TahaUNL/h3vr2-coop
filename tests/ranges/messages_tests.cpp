// What goes over the wire comes back as it was, and what is damaged is noticed.
#include <cmath>
#include <limits>

#include "game/ranges/messages.hpp"
#include "net/random.hpp"
#include "testing.hpp"

using namespace coop;
using namespace coop::ranges;

namespace {

Hole random_hole(net::Random& r) {
    return Hole::of({float(r.between(-0.5, 0.5)), float(r.between(-0.5, 0.5))}, float(r.between(0, 0.4)), float(r.unit()), 1 + r.below(20));
}

Look random_look(net::Random& r) {
    Look look;
    look.place = u8(r.below(11));
    for (int i = r.below(14); i > 0; i--) look.add(random_hole(r));
    return look;
}

Act random_act(net::Random& r) {
    Act a;
    a.what = Act::What(r.below(int(Act::What::End) + 1));
    a.target = u8(r.below(a.what == Act::What::Post ? Course::kMostPosts : kMostTargets));
    a.course = a.what > Act::What::Timed || (a.what != Act::What::Timed && r.chance(0.5));
    if (a.course) a.run = u32(r.next());
    if (a.what == Act::What::More) a.to = u8(1 + r.below(255));
    if (a.what == Act::What::Post) a.to = u8(r.below(2));
    if (a.what == Act::What::Shots) {
        a.to = u8(1 + r.below(255));
        a.from = u8(r.below(a.to + 1));
        a.time = r.between(0, 1e6);
        a.struck = u8(r.below(4));
    }
    if (a.what == Act::What::Step) a.from = u8(r.below(4));
    if (a.what == Act::What::Step || a.what == Act::What::Rail || a.what == Act::What::Zones) a.to = u8(r.below(11));
    if (a.what == Act::What::Hole) a.hole = random_hole(r);
    if (a.what == Act::What::Timed) {
        a.run = u32(r.next());
        a.at = {float(r.between(-0.5, 0.5)), float(r.between(-0.5, 0.5)), float(r.between(-0.5, 0.5))};
    }
    return a;
}

Timed random_timed(net::Random& r) {
    Timed t;
    t.number = u32(r.next());
    t.phase = Timed::Phase(r.below(5));
    t.challenge = r.chance(0.2) ? "" : "ChallengeDefs/boltactioninduction";
    t.began = r.between(0, 1e6);
    t.targets = u8(r.below(kMostTargets + 1));
    t.done = t.targets == 0 ? 0 : r.next() >> (64 - t.targets);
    if (t.phase == Timed::Phase::Completed) {
        t.elapsed = float(r.between(0, 300));
        t.points = r.below(6000) - 500;
        t.medal = u8(r.below(4));
    }
    return t;
}

Course random_course(net::Random& r) {
    Course c;
    c.number = 1 + u32(r.below(1000000));
    c.phase = Course::Phase(r.below(int(Course::Phase::Dropped) + 1));
    c.course = r.chance(0.2) ? "" : "ChallengeDefs/IPSCThreeGun";
    c.mode = u8(r.below(3));
    c.targets = u8(r.below(kMostTargets + 1));
    c.posts = u8(r.below(4));
    if (c.phase == Course::Phase::Completed) {
        c.elapsed = float(r.between(0, 300));
        c.points = r.below(400) - 300;
        c.medal = u8(r.below(4));
    }
    return c;
}

template <class T>
std::vector<u8> bytes_of(const T& v) {
    std::vector<u8> out;
    Writer w(out);
    write(w, v);
    return out;
}

bool same(const Act& a, const Act& b) {
    return a.what == b.what && a.target == b.target && a.from == b.from && a.to == b.to && a.hole == b.hole && a.run == b.run && a.at == b.at && a.course == b.course &&
           a.time == b.time && a.struck == b.struck;
}

template <class T, class Read, class Same>
void round_trip(const T& v, Read read, Same equal) {
    const std::vector<u8> bytes = bytes_of(v);
    Reader r(bytes);
    const T back = read(r);
    CHECK(r.done());
    CHECK(equal(v, back));
    for (size_t n = 0; n < bytes.size(); n++) {
        Reader cut(Bytes(bytes).first(n));
        read(cut);
        CHECK_MSG(!cut.done() || n == bytes.size(), "cut to %d of %d bytes and not noticed", int(n), int(bytes.size()));
    }
}

}  // namespace

TEST(Messages_EverythingComesBack) {
    net::Random r(1);
    for (int i = 0; i < 3000; i++) {
        round_trip(random_look(r), read_look, std::equal_to<Look>());
        round_trip(random_act(r), read_act, same);
        round_trip(random_timed(r), read_timed, std::equal_to<Timed>());
        round_trip(random_course(r), read_course, std::equal_to<Course>());
    }
}

TEST(Messages_AHoleIsTheSameForAll) {
    net::Random r(2);
    for (int i = 0; i < 20000; i++) {
        const Vec2 at{float(r.between(-0.5, 0.5)), float(r.between(-0.5, 0.5))};
        const float spread = float(r.between(0, 0.5)), score = float(r.below(256)) / 255;
        const Hole h = Hole::of(at, spread, score, 1 + r.below(12));
        CHECK(std::fabs(h.at().x - at.x) < 2e-5f && std::fabs(h.at().y - at.y) < 2e-5f && std::fabs(h.spread_m() - spread) < 1e-5f);
        CHECK(std::fabs(h.score_1() - score) < 1e-6f);  // the picture that the points come from has 256 steps
        // Written into the game and read from it again it does not move.
        CHECK(Hole::of(h.at(), h.spread_m(), h.score_1(), h.bullets) == h);
    }
}

TEST(Messages_ImpossibleOnesAreRefused) {
    const auto refused = [](const auto& v, auto read) {
        const std::vector<u8> bytes = bytes_of(v);
        Reader r(bytes);
        read(r);
        return !r.done();
    };
    Look look;
    look.count = 11;
    std::vector<u8> bytes = bytes_of(Look{});
    bytes[1] = 11;
    bytes.resize(200);
    Reader too_many(bytes);
    read_look(too_many);
    CHECK(!too_many.ok());

    CHECK(refused(Act{.target = kMostTargets}, read_act));
    for (float bad : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), 11.0f})
        CHECK(refused(Act{.what = Act::What::Timed, .at = {0, bad, 0}}, read_act));
    CHECK(refused(Timed{.began = std::numeric_limits<double>::quiet_NaN()}, read_timed));
    CHECK(refused(Timed{.phase = Timed::Phase::Completed, .elapsed = std::numeric_limits<float>::infinity()}, read_timed));
    CHECK(refused(Timed{.targets = 65}, read_timed));
    CHECK(refused(Timed{.targets = 4, .done = 0x10}, read_timed));
    CHECK(refused(Timed{.phase = Timed::Phase::Completed, .medal = 4}, read_timed));

    // In a course.
    using What = Act::What;
    CHECK(refused(Act{.what = What::Timed, .course = true, .run = 1}, read_act));
    for (const What only : {What::More, What::Shots, What::Post, What::End}) CHECK(refused(Act{.what = only, .to = 1}, read_act));
    CHECK(refused(Act{.what = What::Shots, .to = 0, .course = true}, read_act));
    CHECK(!refused(Act{.what = What::Shots, .to = 0, .course = true, .struck = 1}, read_act));  // the bullet of a shot that was told before
    CHECK(refused(Act{.what = What::Shots, .from = 2, .to = 1, .course = true}, read_act));
    for (const double bad : {std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity()}) CHECK(refused(Act{.what = What::Shots, .to = 1, .course = true, .time = bad}, read_act));
    CHECK(refused(Act{.what = What::Post, .target = 8, .to = 1, .course = true}, read_act));
    CHECK(refused(Act{.what = What::Post, .to = 2, .course = true}, read_act));
    CHECK(refused(Act{.what = What(u8(What::End) + 1), .course = true}, read_act));
    CHECK(!refused(Act{.what = What::End, .course = true, .run = 7}, read_act));
    const Course fine{.number = 3, .phase = Course::Phase::Completed, .elapsed = 20, .points = -40};
    CHECK(!refused(fine, read_course));
    for (const auto& spoil : {+[](Course& c) { c.number = 0; }, +[](Course& c) { c.targets = 65; }, +[](Course& c) { c.medal = 4; }, +[](Course& c) { c.elapsed = -1; },
                              +[](Course& c) { c.elapsed = std::numeric_limits<float>::infinity(); }}) {
        Course c = fine;
        spoil(c);
        CHECK(refused(c, read_course));
    }
}

TEST(Messages_ACourseFitsIntoItsField) {
    Course c{.number = 0xFFFFFFFF, .phase = Course::Phase::Completed, .course = std::string(100, 'x'), .elapsed = 99999, .points = -2000000};
    CHECK(bytes_of(c).size() <= 140);
    CHECK(bytes_of(Look{}).size() <= 2);
}

TEST(Messages_Garbage) {
    net::Random r(3);
    for (int i = 0; i < 50000; i++) {
        std::vector<u8> bytes(size_t(r.below(80)));
        for (u8& b : bytes) b = u8(r.next());
        Reader a(bytes), b(bytes), c(bytes), d(bytes);
        const Look look = read_look(a);
        CHECK(look.count <= Look::kHoles);
        const Act act = read_act(b);
        if (b.ok()) CHECK(act.target < kMostTargets);
        const Timed timed = read_timed(c);
        if (c.ok()) CHECK(timed.targets <= kMostTargets && std::isfinite(timed.began));
        const Course course = read_course(d);
        if (d.ok()) CHECK(course.number != 0 && course.targets <= kMostTargets);
    }
}
