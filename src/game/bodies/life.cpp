#include "game/bodies/life.hpp"

#include <algorithm>
#include <bit>

#include "base/hash.hpp"
#include "base/mutation.hpp"

namespace coop::bodies {

using puppet::kLinks;

Push push_of(const Hurt& hurt, int link) {
    Push push;
    float impulse = 0;
    switch (hurt.by) {
        case Hurt::By::Bullet:
            // The game's damage of a bullet, 7.5 √p + 3 (0.02 E)^¾, turned round for the speeds of small arms.
            impulse = std::pow(std::max(hurt.amount, 0.0f) / 19, 1.6f);
            push.link = u8(link);
            break;
        case Hurt::By::Blow:
            impulse = 0.2f * std::max(hurt.amount, 0.0f);
            push.link = u8(link);
            break;
        case Hurt::By::Blast:
            // A fragmentation grenade: 30 to 500 damage and 0 to 20 newton seconds, by the same distance. The player
            // is hurt at the head and at the torso with half of it each.
            impulse = 20 * clamp01((2 * hurt.amount - 30) / 470);
            break;
        case Hurt::By::Other: return {};
    }
    const float most = push.link == Push::kAll ? 20.0f : Push::kMost;
    push.impulse = finite(hurt.direction) ? normalized(hurt.direction, {}) * std::min(impulse, most) : Vec3{};
    return push;
}

float share_aimed_at(const Pose& link, Vec3 from) {
    // FragExplosion.Explode: by the box around the shape, and by how far away its middle is.
    const Vec3 up = link.q * Vec3{0, 1, 0};
    const Vec3 box = (Vec3{std::fabs(up.x), std::fabs(up.y), std::fabs(up.z)} * puppet::kLinkCore + Vec3{1, 1, 1} * puppet::kLinkRadius) * 2.0f;
    const float sides = box.x * box.y + box.y * box.z + box.x * box.z, away = dot(link.p - from, link.p - from);
    return clamp01(0.333f * sides / std::max(4 * kPi * away, 1e-6f));
}

namespace {

Spot spot_of(const Spot& known, Vec3 at, const puppet::Links& links) {
    if (known.link != Spot::kNobodyKnows && !COOP_MUT("wounds_go_to_the_nearest_place")) return known;
    const int link = puppet::nearest_link(links, at).link;
    return {link, inverse(links[size_t(link)]).point(at)};
}

/// Where he was hit as a whole: by a blow, by a blast, or by a bullet in the hand.
Spot spot_of(const Hurt& hurt, const puppet::Links& links) {
    if ((hurt.by == Hurt::By::Bullet || hurt.by == Hurt::By::Blow) && finite(hurt.at)) return spot_of(hurt.spot, hurt.at, links);
    // A blast comes from somewhere: it is on that side of the chest.
    return spot_of({}, links[puppet::kTorso].p - normalized(finite(hurt.direction) ? hurt.direction : Vec3{}, {}), links);
}

/// What a link has got of all that has met him.
struct Share {
    float energy = 0;
    Vec3 at;  // in the space of the link; more energy counts more
};
std::array<Share, kLinks> shares_of(const Hurt& hurt, const puppet::Links& links) {
    std::array<Share, kLinks> shares{};
    for (const Piece& p : hurt.pieces) {
        if (!finite(p.at) || !(p.energy > 0)) continue;
        const Spot spot = spot_of(p.spot, p.at, links);
        if (spot.link < 0) continue;
        shares[size_t(spot.link)].energy += p.energy;
        shares[size_t(spot.link)].at += spot.at * p.energy;
    }
    for (Share& s : shares)
        if (s.energy > 0) s.at = s.at / s.energy;
    return shares;
}

/// The nearest place on the skin of a link, in its space.
Vec3 on_the_skin(Vec3 at) {
    const Vec3 inside{0, clamp(at.y, -puppet::kLinkCore, puppet::kLinkCore), 0};
    return inside + normalized(at - inside, {0, 0, 1}) * puppet::kLinkRadius;
}

}  // namespace

std::vector<puppet::Mark> wounds_of(const Hurt& hurt, const puppet::Links& links) {
    std::vector<puppet::Mark> wounds;
    if (hurt.by == Hurt::By::Other || !(hurt.amount > 0)) return wounds;
    const auto wound = [&](int link, Vec3 at, float amount) {
        puppet::Mark& mark = wounds.emplace_back(puppet::wound_of(link, on_the_skin(at), amount));
        if (hurt.by == Hurt::By::Bullet) mark.bleeding = puppet::bleeding_of_bullet(amount);
    };
    const std::array<Share, kLinks> shares = shares_of(hurt, links);
    float all = 0;
    for (const Share& s : shares) all += s.energy;
    if (all > 0) {
        for (int i = 0; i < kLinks; i++)
            if (const Share& s = shares[size_t(i)]; s.energy > 0) wound(i, s.at, hurt.amount * s.energy / all);
    } else if (const Spot spot = spot_of(hurt, links); spot.link >= 0) {
        wound(spot.link, spot.at, hurt.amount);
    }
    return wounds;
}

std::optional<puppet::Mark> only_for_me(const Hurt& hurt, const puppet::Links& links) {
    if (!(hurt.cost > 0) || !finite(hurt.at) || COOP_MUT("a_fall_is_nowhere")) return {};
    const Spot spot = spot_of(Spot{}, hurt.at, links);
    return puppet::wound_of(spot.link, on_the_skin(spot.at), hurt.cost);
}

int link_pushed(const Hurt& hurt, const puppet::Links& links) {
    const std::array<Share, kLinks> shares = shares_of(hurt, links);
    const auto most = std::max_element(shares.begin(), shares.end(), [](const Share& a, const Share& b) { return a.energy < b.energy; });
    if (most->energy > 0) return int(most - shares.begin());
    const Spot spot = spot_of(hurt, links);
    return spot.link >= 0 ? spot.link : puppet::nearest_link(links, hurt.at).link;  // whose hand it is
}

std::array<float, kLinks> strain_of(const Hurt& hurt, const puppet::Links& links) {
    std::array<float, kLinks> lost{};
    // ForceExplosion.Explode: a twentieth of its damage from every link. My player is told of it twice, with half of it each.
    if (hurt.by == Hurt::By::Blast) lost.fill(hurt.amount > 0 ? 0.05f * hurt.amount : 0);
    if (hurt.by != Hurt::By::Bullet) return lost;

    // DamageCalculator.CalculateBallisticSosigDamage for a plain sosig. All that meets one link in a frame counts together.
    constexpr float kFrail[kLinks] = {0.6f, 0.7f, 1, 2};
    struct Met {
        float energy = 0;
        Vec3 at, way;
    } met[kLinks];
    for (const Piece& p : hurt.pieces) {
        if (!finite(p.at) || !finite(p.way) || !(p.energy > 0)) continue;
        const Spot spot = COOP_MUT("all_fragments_hit_one_limb") ? spot_of(Spot{}, hurt.pieces[0].at, links) : spot_of(p.spot, p.at, links);
        if (spot.link < 0) continue;
        const int link = spot.link;
        Met& m = met[link];
        // A grenade aims at every link of a figure, but at my player as at one tall thing, and three fragments stand for all
        // that are due to him. So one that finds a link here stands for all that are due to this link.
        if (p.thrown > 0 && !COOP_MUT("grenades_aim_at_all_of_him")) m.energy = std::max(m.energy, p.thrown * share_aimed_at(links[size_t(link)], p.from));
        else m.energy += p.energy;
        m.at += spot.at;
        m.way += inverse(links[size_t(link)].q) * normalized(p.way, {});
    }
    for (int i = 0; i < kLinks; i++) {
        // Damage goes by the energy to the power of three quarters, so this is what armour has left of the energy.
        const float strong = 0.02f * met[i].energy * std::pow(clamp01(hurt.armour), 4 / 3.0f) - 5;
        if (!(strong > 0)) continue;
        // Straight through the middle of the link, seen along it, or past it.
        const Vec3 out = normalized(Vec3{met[i].at.x, 0, met[i].at.z}, {}), back = normalized(Vec3{-met[i].way.x, 0, -met[i].way.z}, {});
        const float straight = clamp01(dot(out, back) * dot(out, back));
        const float share = 0.01f + 0.99f * straight * straight * (3 - 2 * straight);
        lost[size_t(i)] = 0.05f * strong * std::sqrt(strong) * kFrail[i] * share * std::max(hurt.round, 0.0f);
    }
    return lost;
}

void add_push(puppet::Motions& motions, const Push& push) {
    constexpr float kMostSpeed = 8;
    for (int i = 0; i < kLinks; i++) {
        if (push.link != Push::kAll && push.link != i) continue;
        const Vec3 speed = push.impulse / puppet::kLinkMass[size_t(i)];
        const float size = length(speed);
        motions[size_t(i)].velocity += size > kMostSpeed ? speed * (kMostSpeed / size) : speed;
    }
}

puppet::Motions motions_between(const puppet::Links& before, const puppet::Links& now, float seconds) {
    puppet::Motions motions{};
    if (!(seconds > 0)) return motions;
    for (size_t i = 0; i < now.size(); i++)
        motions[i] = {(now[i].p - before[i].p) / seconds, rotation_vector(normalized(now[i].q * inverse(before[i].q))) / seconds};
    return motions;
}

void measure(puppet::Motions& motions, const puppet::Links& before, const puppet::Links& now, float dt) {
    if (!(dt > 0)) return;
    const float share = clamp01(dt / 0.05f);
    const puppet::Motions in_this_frame = motions_between(before, now, dt);
    for (size_t i = 0; i < now.size(); i++) {
        motions[i].velocity = lerp(motions[i].velocity, in_this_frame[i].velocity, share);
        motions[i].spin = lerp(motions[i].spin, in_this_frame[i].spin, share);
    }
}

void Limbs::strain(int link, float integrity, float severed) {
    if (link < 0 || link >= kLinks) return;
    if (COOP_MUT("limbs_never_come_off")) return;
    if (integrity > 0) lost_[link] += integrity;
    if (severed > 0) cut_[link] += severed;
}
void Limbs::mend(float share) {
    if (!(share > 0) || COOP_MUT("limbs_never_mend")) return;
    for (int i = 0; i < kLinks; i++) {
        lost_[i] = share >= 1 ? 0 : std::max(lost_[i] - 100 * share, 0.0f);
        cut_[i] = share >= 1 ? 0 : std::max(cut_[i] - share, 0.0f);
    }
}
u8 Limbs::exploded() const {
    u8 bits = 0;
    for (int i = 0; i < kLinks; i++) bits |= u8((lost_[i] >= 100) << i);
    return bits;
}
u8 Limbs::severed() const {
    u8 bits = 0;
    for (int i = 1; i < kLinks; i++) bits |= u8((cut_[i] >= 1) << i);  // there is nothing below the lowest
    return bits;
}

void OwnLife::begin() {
    const u8 number = u8(state_.number + 1);
    *this = {};
    state_.number = number;
}

bool OwnLife::set(Life life) {
    if (life == state_.life) return false;
    switch (life) {
        case Life::Waiting: break;
        case Life::Arriving: begin(); break;
        case Life::Alive:
            if (state_.life != Life::Arriving && !COOP_MUT("respawn_is_the_old_life")) begin();
            break;
        case Life::Dead:
            if (state_.life == Life::Waiting) return false;
            settled_ = false;
            break;
        case Life::Leaving:
            if (state_.life == Life::Dead || state_.life == Life::Waiting) return false;
            break;
    }
    state_.life = life;
    laid_down_ = false;
    return true;
}

void OwnLife::lie_down() {
    state_.life = Life::Dead;
    settled_ = laid_down_ = true;
}

void OwnLife::settle(bool by_blow) {
    if (state_.life != Life::Dead || settled_) return;
    settled_ = true;
    state_.exploded = limbs_.exploded();
    state_.severed = limbs_.severed();
    if (by_blow) state_.push = push_;
}

Lives count_lives(std::span<const Counted> players) {
    Lives lives;
    for (const Counted& p : players) {
        if (!p.here || p.silent || p.life == Life::Waiting) lives.away++;
        else if (p.life == Life::Dead) lives.dead++;
        else lives.alive++;
    }
    return lives;
}

CorpseClock::CorpseClock(double now, u64 seed) : random_(mix64(seed + 1)) {
    if (COOP_MUT("corpses_go_their_own_way")) random_ = mix64(std::bit_cast<u64>(now));
    ends_ = now + 15 + 10 * (double(random_ >> 11) * 0x1p-53);
    next_ = ends_;
}

int CorpseClock::burst(double now, u8 there) {
    if (now < next_ || there == 0) return -1;
    random_ = mix64(random_ + 0x9E3779B97F4A7C15ull);
    next_ = now + 0.01 + 0.02 * (double(random_ >> 11) * 0x1p-53);
    int which = int(random_ % u64(std::popcount(there)));
    for (int i = 0; i < kLinks; i++)
        if (there >> i & 1 && which-- == 0) return i;
    return -1;
}

}  // namespace coop::bodies
