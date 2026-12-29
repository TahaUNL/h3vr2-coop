#include "game/ranges/messages.hpp"

#include <algorithm>
#include <cmath>

#include "base/mutation.hpp"

namespace coop::ranges {

namespace {

constexpr float kSheet = 1;       // metres from its middle; the sheets of the game are one metre wide
constexpr float kFarthestHit = 10;  // metres from the middle of a target; the largest is far smaller
constexpr size_t kLongestId = 100;
constexpr float kLongest = 1e6f;  // seconds
constexpr u8 kInCourse = 0x80;    // in the first byte of an act

}  // namespace

// ---- Hole, Look

Hole Hole::of(Vec2 at, float spread, float score, int bullets) {
    return {u16(quantize(at.x, -kSheet, kSheet, 16)), u16(quantize(at.y, -kSheet, kSheet, 16)), u16(quantize(spread, 0, kSheet, 16)),
            u8(quantize(score, 0, 1, 8)), u8(std::clamp(bullets, 1, 255))};
}

Vec2 Hole::at() const { return {dequantize(x, -kSheet, kSheet, 16), dequantize(y, -kSheet, kSheet, 16)}; }
float Hole::spread_m() const { return dequantize(spread, 0, kSheet, 16); }
float Hole::score_1() const { return dequantize(score, 0, 1, 8); }

void Look::add(const Hole& hole) {
    if (count == kHoles) {
        std::copy(holes.begin() + 1, holes.end(), holes.begin());
        count--;
    }
    holes[count++] = hole;
}

bool operator==(const Look& a, const Look& b) {
    return a.place == b.place && a.count == b.count && std::equal(a.holes.begin(), a.holes.begin() + a.count, b.holes.begin());
}

// ---- as bytes

namespace {

void write(Writer& w, const Hole& h) {
    w.u16(h.x);
    w.u16(h.y);
    w.u16(h.spread);
    w.u8(h.score);
    w.u8(h.bullets);
}

Hole read_hole(Reader& r) {
    Hole h;
    h.x = r.u16();
    h.y = r.u16();
    h.spread = r.u16();
    h.score = r.u8();
    h.bullets = r.u8();
    return h;
}

}  // namespace

void write(Writer& w, const Look& look) {
    w.u8(look.place);
    w.u8(look.count);
    for (int i = 0; i < look.count; i++) write(w, look.holes[size_t(i)]);
}

Look read_look(Reader& r) {
    Look look;
    look.place = r.u8();
    const u8 count = r.u8();
    if (count > Look::kHoles) r.fail();
    for (int i = 0; r.ok() && i < count; i++) look.add(read_hole(r));
    return look;
}

void write(Writer& w, const Act& a) {
    w.u8(u8(a.what) | (a.course ? kInCourse : 0));
    w.u8(a.target);
    if (a.course) w.varint(a.run);
    switch (a.what) {
        case Act::What::Step:
            w.u8(a.from);
            w.u8(a.to);
            break;
        case Act::What::Rail:
        case Act::What::Zones:
        case Act::What::More:
        case Act::What::Post: w.u8(a.to); break;
        case Act::What::Hole: write(w, a.hole); break;
        case Act::What::Clear: break;
        case Act::What::Timed:
            w.varint(a.run);
            for (float v : {a.at.x, a.at.y, a.at.z}) w.f32(v);
            break;
        case Act::What::Shots:
            w.u8(a.to);
            w.u8(a.from);
            w.u8(a.struck);
            w.f64(a.time);
            break;
        case Act::What::End: break;
    }
}

Act read_act(Reader& r) {
    Act a;
    const u8 kind = r.u8();
    a.course = (kind & kInCourse) != 0;
    a.what = Act::What(kind & ~kInCourse);
    a.target = r.u8();
    if (a.what > Act::What::End || a.target >= kMostTargets) r.fail();
    if (a.course) a.run = u32(r.count(0xFFFFFFFF));
    // Some are only possible in a course, and the timed challenge is none.
    if (a.course ? a.what == Act::What::Timed : a.what > Act::What::Timed) r.fail();
    switch (a.what) {
        case Act::What::Step:
            a.from = r.u8();
            a.to = r.u8();
            break;
        case Act::What::Rail:
        case Act::What::Zones:
        case Act::What::More: a.to = r.u8(); break;
        case Act::What::Hole: a.hole = read_hole(r); break;
        case Act::What::Clear: break;
        case Act::What::Timed:
            a.run = u32(r.count(0xFFFFFFFF));
            a.at.x = r.f32();
            a.at.y = r.f32();
            a.at.z = r.f32();
            // Written so that a number that is none fails it.
            if (!(length_sq(a.at) <= kFarthestHit * kFarthestHit) && !COOP_MUT("hits_from_nowhere")) r.fail();
            break;
        case Act::What::Shots:
            a.to = r.u8();
            a.from = r.u8();
            a.struck = r.u8();
            a.time = r.f64();
            if ((a.to == 0 && a.struck == 0) || a.from > a.to || !std::isfinite(a.time)) r.fail();
            break;
        case Act::What::Post:
            a.to = r.u8();
            if (a.target >= Course::kMostPosts || a.to > 1) r.fail();
            break;
        case Act::What::End: break;
    }
    return a;
}

void write(Writer& w, const Timed& t) {
    w.varint(t.number);
    w.u8(u8(t.phase));
    w.str(t.challenge, kLongestId);
    w.f64(t.began);
    w.u8(t.targets);
    w.varint(t.done);
    if (t.phase != Timed::Phase::Completed) return;
    w.f32(t.elapsed);
    w.zigzag(t.points);
    w.u8(t.medal);
}

Timed read_timed(Reader& r) {
    Timed t;
    t.number = u32(r.count(0xFFFFFFFF));
    t.phase = r.enumeration(Timed::Phase::Dropped);
    t.challenge = r.str(kLongestId);
    t.began = r.f64();
    t.targets = r.u8();
    t.done = r.varint();
    if (!std::isfinite(t.began) || t.targets > kMostTargets) r.fail();
    if (t.targets < 64 && t.done >> t.targets) r.fail();
    if (t.phase != Timed::Phase::Completed) return t;
    t.elapsed = r.f32();
    t.points = i32(r.zigzag());
    t.medal = r.u8();
    if (!std::isfinite(t.elapsed) || t.medal > 3) r.fail();
    return t;
}

void write(Writer& w, const Course& c) {
    w.varint(c.number);
    w.u8(u8(c.phase));
    w.str(c.course, kLongestId);
    w.u8(c.mode);
    w.u8(c.targets);
    w.u8(c.posts);
    if (c.phase != Course::Phase::Completed) return;
    w.f32(c.elapsed);
    w.zigzag(c.points);
    w.u8(c.medal);
}

Course read_course(Reader& r) {
    Course c;
    c.number = u32(r.count(0xFFFFFFFF));
    c.phase = r.enumeration(Course::Phase::Dropped);
    c.course = r.str(kLongestId);
    c.mode = r.u8();
    c.targets = r.u8();
    c.posts = r.u8();
    if (c.number == 0 || c.targets > kMostTargets) r.fail();
    if (c.phase != Course::Phase::Completed) return c;
    c.elapsed = r.f32();
    c.points = i32(r.zigzag());
    c.medal = r.u8();
    if (!(c.elapsed >= 0 && c.elapsed < kLongest) || c.medal > 3) r.fail();
    return c;
}

}  // namespace coop::ranges
