#include "game/combat/limits.hpp"

#include <algorithm>
#include <cmath>

#include "base/mutation.hpp"
#include "game/combat/claims.hpp"
#include "game/combat/place.hpp"

namespace coop::combat {

const char* name_of(Refusal r) {
    static const char* const names[] = {"none", "nonsense", "too many", "too far", "too much", "gone", "not in play", "friendly fire is off", "failed"};
    static_assert(std::size(names) == size_t(Refusal::kCount));
    return r < Refusal::kCount ? names[size_t(r)] : "?";
}

float bullet_damage(std::span<const Contact> contacts) {
    float joules = 0, momentum = 0;
    for (const Contact& c : contacts) {
        joules += energy_given(c);
        momentum += momentum_given(c);
    }
    const float e = std::sqrt(std::max(joules, 0.0f) * 0.02f);
    return 7.5f * std::sqrt(std::max(momentum, 0.0f)) + 3 * e * std::sqrt(e);
}

namespace {

/// Every comparison is written so that a number that is none fails it.
bool within(float v, float lo, float hi) { return v >= lo && v <= hi; }
bool within(Vec3 v, float most) { return length_sq(v) <= most * most; }

Refusal check(const Contact& c) {
    if (c.type != Contact::Type::Enter && c.type != Contact::Type::Ricochet) return Refusal::Nonsense;
    if (!within(c.velocity, kFastest) || !within(c.after_shell, kFastest) || !within(c.after, kFastest)) return Refusal::TooMuch;
    if (!(c.mass > 0) || !within(c.mass, 0, kHeaviest) || !within(c.mass_after_shell, 0, kHeaviest) || !within(c.mass_after, 0, kHeaviest)) return Refusal::TooMuch;
    if (!within(c.normal, 1.1f)) return Refusal::Nonsense;
    return Refusal::None;
}

/// Not far from the skin of this part.
bool on_body(Part part, Vec3 at) {
    if (COOP_MUT("hits_from_afar")) return true;
    const Stick shape = stick_of(part, {});
    return within(at - closest(shape, {at, at, 0}).on_first, shape.radius + kReach);
}

Refusal check(std::span<const Contact> contacts, float speed) {
    if (contacts.empty() || contacts.size() > kMostContacts) return Refusal::Nonsense;
    if (!within(speed, 0, kFastest)) return Refusal::TooMuch;
    for (const Contact& c : contacts)
        if (Refusal r = check(c); r != Refusal::None) return r;
    return within(bullet_damage(contacts), 0, kMostBulletDamage) ? Refusal::None : Refusal::TooMuch;
}

bool on_link(const puppet::Mark& m) { return m.link < puppet::kLinks && within(m.at, 1 + kReach) && (!m.line || within(m.to, 1 + kReach)); }

}  // namespace

Refusal check(const PlayerHit& h) {
    if (h.empty() || h.attacker >= rep::kMaxPeers || h.victim >= rep::kMaxPeers || h.attacker == h.victim) return Refusal::Nonsense;
    for (const PlayerHit::Bullets& b : h.bullets) {
        if (Refusal r = check(b.contacts, b.speed); r != Refusal::None) return r;
        for (const Contact& c : b.contacts)
            if (!on_body(b.part, c.at)) return Refusal::TooFar;
    }
    for (const PlayerHit::Blow& b : h.blows) {
        if (!within(b.amount, 0, kHardestBlow)) return Refusal::TooMuch;
        if (!on_body(b.part, b.at)) return Refusal::TooFar;
        if (!within(b.direction, 1000)) return Refusal::Nonsense;
    }
    for (const puppet::Mark& m : h.marks)
        if (!on_link(m)) return Refusal::TooFar;
    for (const PlayerHit::Strain& s : h.strain)
        if (!within(s.integrity, 0, kMostCall) || !within(s.severed, 0, kMostCall)) return Refusal::TooMuch;
    return Refusal::None;
}

Refusal check(const EnemyHit& h) {
    if (h.empty()) return Refusal::Nonsense;
    for (float joules : h.on_weapon)
        if (!within(joules, 0, kMostCall)) return Refusal::TooMuch;
    for (const EnemyHit::Push& p : h.pushes)
        if (!within(p.push, kHardestPush) || !within(p.turn, kHardestPush)) return Refusal::TooMuch;
    for (const puppet::Hit& c : h.calls) {
        if (c.link < 0 || c.link >= puppet::kLinks || c.leaf >= puppet::Leaf::Paint) return Refusal::Nonsense;
        // Nothing that my player does makes an enemy healthier.
        for (float v : {c.amount, c.integrity, c.stagger, c.mustard, c.bleeding, c.trauma, c.impact})
            if (!within(v, 0, kMostCall)) return Refusal::TooMuch;
        if (!within(c.at, 1 + kReach)) return Refusal::TooFar;
        if (!within(c.normal, kFastest) || !within(c.direction, kFastest)) return Refusal::Nonsense;
    }
    for (const puppet::Mark& m : h.marks)
        if (!on_link(m)) return Refusal::TooFar;
    return Refusal::None;
}

Refusal check(const DroneHit& h) {
    const auto on_piece = [](Vec3 at) { return within(at, 1.5f + kReach); };
    if (!h.contacts.empty()) {
        if (Refusal r = check(h.contacts, h.speed); r != Refusal::None) return r;
        for (const Contact& c : h.contacts)
            if (!on_piece(c.at)) return Refusal::TooFar;
        return Refusal::None;
    }
    if (!within(h.strength, 0, 1000)) return Refusal::TooMuch;
    if (h.sound > 3 || !within(h.normal, 1.1f)) return Refusal::Nonsense;
    return on_piece(h.at) ? Refusal::None : Refusal::TooFar;
}

double weight(const PlayerHit& h) { return h.bullets.empty() && h.blows.empty() ? 0.2 : 1.0; }

bool Rate::take(double time, double amount) {
    left_ = std::min(per_second_, left_ + std::max(time - at_, 0.0) * per_second_);
    at_ = std::max(at_, time);
    if (COOP_MUT("no_rate_limit")) return true;
    if (left_ < amount) return false;
    left_ -= amount;
    return true;
}

}  // namespace coop::combat
