// Messages with random content, for the tests of the encoders and the limits.
#pragma once

#include <cstring>

#include "game/combat/messages.hpp"
#include "net/random.hpp"

namespace coop::combat {

struct Maker {
    net::Random r;
    explicit Maker(u64 seed) : r(seed) {}

    /// Any number at all, from the smallest to the largest: what the game really computes has all its bits set.
    float wild() {
        for (;;) {
            const float v = std::bit_cast<float>(u32(r.next()));
            if (std::isfinite(v)) return v;
        }
    }
    float tame(float lo, float hi) { return float(r.between(lo, hi)); }
    Vec3 wild3() { return {wild(), wild(), wild()}; }
    Vec3 tame3(float most) { return {tame(-most, most), tame(-most, most), tame(-most, most)}; }
    Vec3 unit() { return normalized(tame3(1)); }
    Item item() { return Item(r.below(0x10000)); }
    rep::EntityId entity() { return rep::EntityId(r.next() >> 38); }
    u32 any() { return u32(r.next()); }
    bool coin() { return r.chance(0.5); }
    Pose pose() { return {wild3(), unpack_quat48(pack_quat48(normalized(Quat{tame(-1, 1), tame(-1, 1), tame(-1, 1), tame(-1, 1)})))}; }

    /// `possible`: like in the game, so that the limits let it through.
    Contact contact(bool possible = false) {
        Contact c;
        c.type = possible ? (coin() ? Contact::Type::Enter : Contact::Type::Ricochet) : Contact::Type(r.below(5));
        c.depth = u8(r.below(256));
        const auto vector = [&] { return possible ? tame3(500) : wild3(); };
        const auto mass = [&] { return possible ? tame(0.0001f, 0.04f) : wild(); };
        c.velocity = vector();
        c.after_shell = coin() ? c.velocity : possible ? c.velocity * tame(0.1f, 1) : vector();
        c.after = coin() ? Vec3{} : possible ? c.after_shell * tame(0, 1) : vector();
        c.mass = mass();
        c.mass_after_shell = coin() ? c.mass : possible ? c.mass * tame(0.5f, 1) : mass();
        c.mass_after = coin() ? c.mass_after_shell : possible ? c.mass_after_shell * tame(0.5f, 1) : mass();
        c.at = possible ? tame3(0.1f) : wild3();
        c.normal = possible ? unit() : wild3();
        return c;
    }
    puppet::Mark mark() {
        puppet::Mark m;
        m.link = u8(r.below(4));
        m.line = coin();
        m.at = tame3(0.15f);
        if (m.line) m.to = tame3(0.15f);
        m.radius = tame(0.03f, 0.3f);
        m.damage = tame(0, 4);
        m.deform = tame(0, 4);
        return m;
    }
    puppet::Hit call(u32 stroke, bool possible = false) {
        puppet::Hit h;
        h.blow = puppet::Blow(r.below(5));
        h.leaf = puppet::Leaf(r.below(5));
        h.stroke = stroke;
        h.link = r.below(4);
        const auto number = [&] { return possible ? tame(0, 1000) : wild(); };
        h.amount = number();
        h.at = possible ? tame3(0.2f) : wild3();
        h.normal = possible ? unit() : wild3();
        h.direction = possible ? tame3(100) : wild3();
        if (h.leaf == puppet::Leaf::TookDamage) {
            for (float* v : {&h.integrity, &h.stagger, &h.mustard, &h.bleeding, &h.trauma, &h.impact}) *v = number();
            h.penetrated = coin();
            h.exit_wound = coin();
        }
        return h;
    }

    Shot shot() {
        Shot s;
        s.number = any();
        s.enemy = coin() ? entity() : rep::kNoEntity;
        s.gun = item();
        s.ammo = item();
        s.device = item();
        s.barrel = u8(r.below(4));
        s.loud = coin();
        s.subsonic = coin();
        s.suppressed = coin();
        s.launched = coin();
        s.smoke = from_half(to_half(tame(0, 1)));
        s.flash = from_half(to_half(tame(0, 1)));
        s.muzzle = wild3();
        if (s.launched) {
            s.launch = coin() ? any() : 0;
            s.grips = u8(r.below(256));
            s.flight = {pose(), wild3(), wild3(), coin()};
            return s;
        }
        if (s.enemy != rep::kNoEntity && coin()) s.target = rep::PeerId(r.below(rep::kMaxPeers)), s.aimed = wild3();
        s.count = r.below(coin() ? 3 : 30);
        for (int i = 0; i < (s.cone() ? 1 : s.count); i++) s.velocity[size_t(i)] = wild3();
        if (s.cone()) {
            s.spread = wild();
            s.seed = any();
        }
        return s;
    }
    PlayerHit player_hit(bool possible = false) {
        PlayerHit h;
        h.number = any();
        h.attacker = u8(r.below(4));
        h.victim = u8((h.attacker + 1 + r.below(3)) % 4);
        const int groups = r.below(kParts + 1);
        for (int i = 0; i < groups; i++) {
            PlayerHit::Bullets& b = h.bullets.emplace_back();
            b.part = Part(i);
            b.ammo = item();
            b.gun = item();
            b.speed = possible ? tame(100, 1100) : wild();
            for (int k = 1 + r.below(possible ? 3 : 20); k > 0; k--) b.contacts.push_back(contact(possible));
        }
        for (int k = r.below(3); k > 0; k--) {
            PlayerHit::Blow& b = h.blows.emplace_back();
            b.part = Part(r.below(kParts));
            b.weapon = item();
            b.amount = possible ? tame(1, 75) : wild();
            b.at = possible ? tame3(0.1f) : wild3();
            b.direction = possible ? tame3(10) : wild3();
        }
        for (int k = r.below(4); k > 0; k--) h.marks.push_back(mark());
        for (PlayerHit::Strain& s : h.strain)
            if (coin()) s = {possible ? tame(0, 100) : wild(), possible ? tame(0, 1) : wild()};
        return h;
    }
    EnemyHit enemy_hit(bool possible = false) {
        EnemyHit h;
        h.number = any();
        if (coin()) h.thing = entity();
        if (h.thing == rep::kNoEntity) h.fist = u8(r.below(3));
        u32 stroke = 0;
        for (int k = 1 + r.below(12); k > 0; k--) {
            puppet::Hit c = call(stroke, possible);
            if (!h.calls.empty() && coin()) {  // the same bullet, the same place
                c.at = h.calls.back().at;
                c.normal = h.calls.back().normal;
                c.direction = h.calls.back().direction;
            }
            h.calls.push_back(c);
            stroke += u32(r.below(2));
        }
        if (coin()) h.on_weapon[size_t(r.below(2))] = possible ? tame(0, 4000) : wild();
        // They go over in half precision, and of what is as large as nothing else here only what fits into it.
        const auto half = [&](Vec3 v) { return Vec3{from_half(to_half(v.x)), from_half(to_half(v.y)), from_half(to_half(v.z))}; };
        for (EnemyHit::Push& p : h.pushes)
            if (r.below(3) == 0) p = {half(tame3(40)), half(tame3(8))};
        for (int k = r.below(4); k > 0; k--) h.marks.push_back(mark());
        return h;
    }
    DroneHit drone_hit(bool possible = false) {
        DroneHit h;
        h.number = any();
        h.piece = u8(r.below(6));
        h.gun = item();
        if (coin()) {
            h.ammo = item();
            h.speed = possible ? tame(100, 1100) : wild();
            for (int k = 1 + r.below(possible ? 3 : 12); k > 0; k--) h.contacts.push_back(contact(possible));
        } else {
            h.strength = possible ? tame(1, 40) : wild();
            h.sound = u8(r.below(4));
            h.at = possible ? tame3(0.2f) : wild3();
            h.normal = possible ? unit() : wild3();
        }
        return h;
    }
    HitResult result() {
        HitResult h;
        h.number = any();
        h.claim = any();
        h.refusal = u8(r.below(8));
        h.dead = coin(), h.bare = coin();
        h.health = wild();
        for (int k = r.below(6); k > 0; k--) h.damage.push_back(wild());
        return h;
    }
    Blast blast() { return {any(), item(), entity(), coin() ? entity() : rep::kNoEntity, coin() ? rep::PeerId(r.below(rep::kMaxPeers)) : rep::kNoPeer, any(), pose()}; }
    Swing swing() { return {any(), entity(), item(), wild(), wild(), wild()}; }
    Capsule capsule() { return {any(), item(), entity(), u8(r.below(2)), pose()}; }
};

// ---- the same, bit by bit

template <class T>
bool bits(const T& a, const T& b) {
    return std::memcmp(&a, &b, sizeof(T)) == 0;
}
inline bool equal(float a, float b) { return bits(a, b); }
inline bool equal(const Contact& a, const Contact& b) {
    return a.type == b.type && a.depth == b.depth && bits(a.velocity, b.velocity) && bits(a.after_shell, b.after_shell) && bits(a.after, b.after) &&
           bits(a.mass, b.mass) && bits(a.mass_after_shell, b.mass_after_shell) && bits(a.mass_after, b.mass_after) && bits(a.at, b.at) && bits(a.normal, b.normal);
}
inline bool equal(const puppet::Mark& a, const puppet::Mark& b) {  // for the eye only
    return a.link == b.link && a.line == b.line && distance(a.at, b.at) < 0.005f && distance(a.to, b.to) < 0.005f && std::fabs(a.radius - b.radius) < 0.01f;
}
inline bool equal(const puppet::Hit& a, const puppet::Hit& b) {
    return a.blow == b.blow && a.leaf == b.leaf && a.stroke == b.stroke && a.link == b.link && bits(a.amount, b.amount) && bits(a.at, b.at) && bits(a.normal, b.normal) &&
           bits(a.direction, b.direction) && bits(a.integrity, b.integrity) && bits(a.stagger, b.stagger) && bits(a.mustard, b.mustard) && bits(a.bleeding, b.bleeding) &&
           bits(a.trauma, b.trauma) && bits(a.impact, b.impact) && a.penetrated == b.penetrated && a.exit_wound == b.exit_wound;
}
template <class T>
bool equal(const std::vector<T>& a, const std::vector<T>& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); i++)
        if (!equal(a[i], b[i])) return false;
    return true;
}
inline bool equal(const Pose& a, const Pose& b) { return bits(a.p, b.p) && std::fabs(dot(a.q, b.q)) > 0.99999f; }
inline bool equal(const Shot& a, const Shot& b) {
    for (size_t i = 0; i < a.velocity.size(); i++)
        if (!bits(a.velocity[i], b.velocity[i])) return false;
    if (a.launch != b.launch || a.grips != b.grips || a.flight.held != b.flight.held || !equal(a.flight.pose, b.flight.pose) || !bits(a.flight.velocity, b.flight.velocity) || !bits(a.flight.spin, b.flight.spin)) return false;
    return a.number == b.number && a.enemy == b.enemy && a.gun == b.gun && a.ammo == b.ammo && a.device == b.device && a.barrel == b.barrel && a.loud == b.loud &&
           a.subsonic == b.subsonic && a.suppressed == b.suppressed && a.launched == b.launched && bits(a.smoke, b.smoke) && bits(a.flash, b.flash) &&
           bits(a.muzzle, b.muzzle) && a.count == b.count && bits(a.spread, b.spread) && a.seed == b.seed && a.target == b.target && bits(a.aimed, b.aimed);
}
inline bool equal(const PlayerHit::Bullets& a, const PlayerHit::Bullets& b) {
    return a.part == b.part && a.ammo == b.ammo && a.gun == b.gun && bits(a.speed, b.speed) && equal(a.contacts, b.contacts);
}
inline bool equal(const PlayerHit::Blow& a, const PlayerHit::Blow& b) {
    return a.part == b.part && a.weapon == b.weapon && bits(a.amount, b.amount) && bits(a.at, b.at) && bits(a.direction, b.direction);
}
inline bool equal(const PlayerHit& a, const PlayerHit& b) {
    for (size_t i = 0; i < a.strain.size(); i++)
        if (!bits(a.strain[i], b.strain[i])) return false;
    return a.number == b.number && a.attacker == b.attacker && a.victim == b.victim && equal(a.bullets, b.bullets) && equal(a.blows, b.blows) && equal(a.marks, b.marks);
}
inline bool equal(const EnemyHit& a, const EnemyHit& b) {
    return a.number == b.number && a.thing == b.thing && a.fist == b.fist && equal(a.calls, b.calls) && equal(a.marks, b.marks) && bits(a.on_weapon[0], b.on_weapon[0]) && bits(a.on_weapon[1], b.on_weapon[1]) && a.pushes == b.pushes;
}
inline bool equal(const DroneHit& a, const DroneHit& b) {
    return a.number == b.number && a.piece == b.piece && a.ammo == b.ammo && a.gun == b.gun && bits(a.speed, b.speed) && equal(a.contacts, b.contacts) &&
           bits(a.strength, b.strength) && a.sound == b.sound && bits(a.at, b.at) && bits(a.normal, b.normal);
}
inline bool equal(const HitResult& a, const HitResult& b) {
    return a.number == b.number && a.claim == b.claim && a.refusal == b.refusal && a.dead == b.dead && a.bare == b.bare && bits(a.health, b.health) && equal(a.damage, b.damage);
}
inline bool equal(const Blast& a, const Blast& b) {
    return a.number == b.number && a.item == b.item && a.entity == b.entity && a.enemy == b.enemy && a.by == b.by && a.launch == b.launch && equal(a.pose, b.pose);
}
inline bool equal(const Swing& a, const Swing& b) {
    return a.number == b.number && a.weapon == b.weapon && a.item == b.item && bits(a.from, b.from) && bits(a.to, b.to) && bits(a.amount, b.amount);
}
inline bool equal(const Capsule& a, const Capsule& b) {
    return a.number == b.number && a.item == b.item && a.entity == b.entity && a.hand == b.hand && equal(a.pose, b.pose);
}

}  // namespace coop::combat
