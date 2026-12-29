#include "game/enemies/posture.hpp"

#include <bit>

#include "base/mutation.hpp"

namespace coop::enemies {

using namespace puppet;

namespace {

/// The link that is sent as it is; the places of the others follow from it.
int base_of(u8 there) {
    for (int link : {kTorso, kUpperLegs, kHead, kLowerLegs})
        if (there >> link & 1) return link;
    return -1;
}

/// f(link, from): every other link that is there, neighbours of the base first. `from` is the link that it hangs
/// on, or the base when the one between is gone.
template <class F>
void outward(u8 there, int base, F&& f) {
    for (int link = base + 1; link < kLinks; link++)
        if (there >> link & 1) f(link, there >> (link - 1) & 1 ? link - 1 : base);
    for (int link = base - 1; link >= 0; link--)
        if (there >> link & 1) f(link, there >> (link + 1) & 1 ? link + 1 : base);
}

/// Where a closed joint puts the middle of `link`. Both rotations and the place of `from` are known.
Vec3 expected(const Links& links, int link, int from) {
    const Pose &a = links[size_t(from)], &b = links[size_t(link)];
    if (link == from + 1) return upper_joint(a) + b.q * Vec3{0, kHalfLink, 0};
    if (link == from - 1) return lower_joint(a) - b.q * Vec3{0, kHalfLink, 0};
    return a.p;
}

}  // namespace

// ---- wire

void write(Writer& w, const Posture& p) {
    // What the reader will have: places are written relative to what he has, not to what is true.
    Links known;
    const auto place = [&](Vec3 at, Vec3 origin) {
        w.vec3_mm(at, origin);
        u8 bytes[16];
        Writer copy(bytes);
        copy.vec3_mm(at, origin);
        return Reader(copy.bytes()).vec3_mm(origin);
    };
    const auto turn = [&](int link) {
        w.quat32(p.links[size_t(link)].q);
        known[size_t(link)].q = unpack_quat32(pack_quat32(p.links[size_t(link)].q));
    };

    w.bits(p.there, kLinks);
    w.bits(p.cut, 2);
    w.bits(u8(p.pace), 2);
    const int base = base_of(p.there);
    if (base < 0) return;
    turn(base);
    known[size_t(base)].p = place(p.links[size_t(base)].p, {});
    outward(p.there, base, [&](int link, int from) {
        turn(link);
        const Vec3 origin = COOP_MUT("posture_true_origin") ? expected(p.links, link, from) : expected(known, link, from);
        known[size_t(link)].p = place(p.links[size_t(link)].p, origin);
    });
}

bool read(Reader& r, Posture& p) {
    Posture got;
    got.there = u8(r.bits(kLinks));
    got.cut = u8(r.bits(2));
    got.pace = Pace(r.bits(2));
    if (const int base = base_of(got.there); base >= 0) {
        got.links[size_t(base)].q = r.quat32();
        got.links[size_t(base)].p = r.vec3_mm({});
        outward(got.there, base, [&](int link, int from) {
            got.links[size_t(link)].q = r.quat32();
            got.links[size_t(link)].p = r.vec3_mm(expected(got.links, link, from));
        });
    }
    if (!r.ok()) return false;
    p = got;
    return true;
}

// ---- between two samples

Posture blend(const rep::Stretch<Posture>& s) {
    Posture out = s.u < 1 ? s.a : s.b;
    const u8 both = s.a.there & s.b.there;
    const int base = base_of(both);
    if (base < 0) return out;
    const size_t b = size_t(base);

    const auto turn = [&](int link) {
        const size_t i = size_t(link);
        const Quat &from = s.a.links[i].q, &to = s.b.links[i].q;
        out.links[i].q = rep::blend(rep::Stretch<Quat>{from, from, to, to, 0, s.length, 0, s.u});
    };
    turn(base);
    const bool past = s.to_a > 0 && (s.before.there >> base & 1), future = s.from_b > 0 && (s.after.there >> base & 1);
    out.links[b].p = rep::blend(rep::Stretch<Vec3>{(past ? s.before : s.a).links[b].p, s.a.links[b].p, s.b.links[b].p,
                                                   (future ? s.after : s.b).links[b].p, past ? s.to_a : 0, s.length,
                                                   future ? s.from_b : 0, s.u});
    outward(both, base, [&](int link, int from) {
        turn(link);
        const Vec3 gap_a = s.a.links[size_t(link)].p - expected(s.a.links, link, from);
        const Vec3 gap_b = s.b.links[size_t(link)].p - expected(s.b.links, link, from);
        out.links[size_t(link)].p = expected(out.links, link, from) + lerp(gap_a, gap_b, s.u);
        if (COOP_MUT("blend_opens_joints")) out.links[size_t(link)].p = lerp(s.a.links[size_t(link)].p, s.b.links[size_t(link)].p, s.u);
    });
    return out;
}

// ---- how much is a change

bool differs(const Posture& sent, const Posture& now) {
    if (sent.there != now.there || sent.cut != now.cut || COOP_MUT("no_dead_zone")) return true;
    constexpr float kMove = 0.002f;
    constexpr float kTurn = 0.9999939f;  // cosine of half of 0.4 degrees
    for (int i = 0; i < kLinks; i++) {
        if (!(now.there >> i & 1)) continue;
        const Pose &a = sent.links[size_t(i)], &b = now.links[size_t(i)];
        if (distance_sq(a.p, b.p) > kMove * kMove || std::fabs(dot(a.q, b.q)) < kTurn) return true;
    }
    return false;
}

bool jumped(const Posture& before, const Posture& now, double seconds) {
    const int base = base_of(before.there & now.there);
    if (base < 0) return false;
    // Nothing in the game throws a body faster than this; what walks or falls stays far below.
    constexpr float kFastest = 40;
    const float way = distance(before.links[size_t(base)].p, now.links[size_t(base)].p);
    return way > 1 && way > kFastest * float(seconds);
}

Vec3 middle(const Posture& p) {
    const int base = base_of(p.there);
    return p.links[size_t(base < 0 ? int(kTorso) : base)].p;
}

void hang_missing(Posture& p) {
    const int base = base_of(p.there);
    if (base < 0 || p.there == kAllLinks) return;
    for (int link = base + 1; link < kLinks; link++) {
        if (p.there >> link & 1) continue;
        p.links[size_t(link)].q = p.links[size_t(link - 1)].q;
        p.links[size_t(link)].p = expected(p.links, link, link - 1);
    }
    for (int link = base - 1; link >= 0; link--) {
        if (p.there >> link & 1) continue;
        p.links[size_t(link)].q = p.links[size_t(link + 1)].q;
        p.links[size_t(link)].p = expected(p.links, link, link + 1);
    }
}

}  // namespace coop::enemies
