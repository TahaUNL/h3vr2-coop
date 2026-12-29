#include "game/combat/claims.hpp"

#include <algorithm>
#include <utility>

#include "base/mutation.hpp"

namespace coop::combat {

namespace {

/// Source and settings of a hit come from its weakest contact, because the game sorts them that way.
template <class Hit>
void add(Hit& hit, const Contact& contact, Item ammo, Item gun, float speed) {
    bool weakest = true;
    for (const Contact& c : hit.contacts) weakest &= energy(contact) < energy(c);
    if (COOP_MUT("strongest_contact_counts")) weakest = !weakest || hit.contacts.empty();
    if (weakest) {
        hit.ammo = ammo;
        hit.gun = gun;
        hit.speed = speed;
    }
    hit.contacts.push_back(contact);
}

}  // namespace

void add_bullet(PlayerHit& hit, Part part, const Contact& contact, Item ammo, Item gun, float speed) {
    size_t all = 0;
    PlayerHit::Bullets* group = nullptr;
    for (PlayerHit::Bullets& b : hit.bullets) {
        all += b.contacts.size();
        if (b.part == part && !COOP_MUT("each_contact_alone")) group = &b;
    }
    if (all >= kMostContacts) return;
    if (!group) {
        group = &hit.bullets.emplace_back();
        group->part = part;
    }
    add(*group, contact, ammo, gun, speed);
}

void add_bullet(DroneHit& hit, const Contact& contact, Item ammo, Item gun, float speed) {
    if (hit.contacts.size() < kMostContacts) add(hit, contact, ammo, gun, speed);
}

void join(PlayerHit::Bullets& sum, const PlayerHit::Bullets& more) {
    for (const Contact& c : more.contacts) add(sum, c, more.ammo, more.gun, more.speed);
}

float blow_amount(bool blade, float strength, float own, Part part) {
    if (!blade && !(strength > kTouch)) return 0;
    const float full = own > 0 ? own : blade ? kBladeGoesIn : strength;
    return std::min(full, kHardestBlow) * (is_hand(part) ? 0.5f : 1.0f);
}

bool Swings::begins(u64 weapon, u64 victim, double now) {
    std::erase_if(last_, [&](const Last& l) { return now - l.at >= kOne; });
    if (!COOP_MUT("every_touch_is_a_blow"))
        for (const Last& l : last_)
            if (l.weapon == weapon && l.victim == victim) return false;
    last_.push_back({weapon, victim, now, now});
    return true;
}

bool Swings::meets(u64 weapon, u64 victim, double now) {
    std::erase_if(last_, [&](const Last& l) { return now - l.at >= kOne; });
    if (COOP_MUT("a_swing_hits_him_again")) return true;
    for (Last& l : last_) {
        if (l.weapon != weapon || l.victim != victim) continue;
        if (now - l.at >= kPause) l.began = now;
        l.at = now;
        return now == l.began;
    }
    last_.push_back({weapon, victim, now, now});
    return true;
}

bool Swings::goes_on(u64 weapon, u64 victim, double now) const {
    constexpr double kFirstMoment = 0.05;  // seconds: the claw of a crowbar that strikes with it is in a guard by then
    for (const Last& l : last_)
        if (l.weapon == weapon && l.victim == victim) return now - l.at < kPause && now - l.began > kFirstMoment;
    return false;
}

// ---- Cuts

void Cuts::add(rep::EntityId enemy, std::span<const puppet::Hit> stroke, double now, std::vector<puppet::Hit>& out, rep::EntityId thing) {
    using puppet::Blow;
    const puppet::Hit& first = stroke.front();
    std::erase_if(cuts_, [&](const Cut& c) { return !c.in && now - c.at >= kMoment; });
    auto c = std::find_if(cuts_.begin(), cuts_.end(), [&](const Cut& one) { return one.blade == first.blade && one.enemy == enemy && one.link == first.into; });
    if (c != cuts_.end() && c->in && now - c->at >= kMoment) {
        out.insert(out.end(), c->waits.begin(), c->waits.end());
        cuts_.erase(c);
        c = cuts_.end();
    }
    if (c != cuts_.end() && !c->in && first.blow == Blow::BladeIn && !COOP_MUT("a_point_goes_in_a_dozen_times")) c->at = now, c->in = true;
    const bool waits = c != cuts_.end() && c->in;
    for (const puppet::Hit& h : stroke) {
        if (!waits || h.leaf == puppet::Leaf::Paint) out.push_back(h);
        else if (!COOP_MUT("a_stab_that_bounces_is_lost")) c->waits.push_back(h);
    }
    if (first.blow != Blow::BladeOut) return;
    if (c == cuts_.end()) c = cuts_.insert(c, Cut{first.blade, enemy, first.into, now});
    c->at = now, c->in = false, c->waits.clear(), c->thing = thing;
}

// ---- EnemyBatch

namespace {

bool numbers_add_up(const puppet::Hit& a, const puppet::Hit& b) {
    return a.blow == puppet::Blow::BladeCuts && b.blow == puppet::Blow::BladeCuts && a.leaf == b.leaf && a.link == b.link && a.weapon == b.weapon;
}

/// Two steps of the same cut are one that went twice as far.
void add_up(puppet::Hit& sum, const puppet::Hit& h) {
    sum.amount += h.amount;
    sum.integrity += h.integrity;
    sum.stagger += h.stagger;
    sum.mustard += h.mustard;
    sum.bleeding += h.bleeding;
    sum.trauma += h.trauma;
    sum.impact = std::max(sum.impact, h.impact);
    sum.penetrated |= h.penetrated;
    sum.exit_wound |= h.exit_wound;
    sum.at = h.at;
    sum.normal = h.normal;
    sum.direction = h.direction;
}

}  // namespace

void EnemyBatch::add(std::span<const puppet::Hit> hits) {
    for (puppet::Hit h : hits) {
        if (h.leaf == puppet::Leaf::Paint) {
            marks_.add(h.mark);
            continue;
        }
        if (h.blow == puppet::Blow::BladeCuts) {
            // A blade that is inside works in every physics step. What it did since the last tick goes over as one step.
            auto same = std::find_if(calls_.begin(), calls_.end(), [&](const puppet::Hit& c) { return numbers_add_up(c, h); });
            if (same != calls_.end()) {
                add_up(*same, h);
                continue;
            }
        }
        if (calls_.size() >= kMostCalls) continue;
        const u32 stroke = h.stroke;
        const bool goes_on = !calls_.empty() && stroke == last_stroke_ && calls_.back().blow == h.blow;
        h.stroke = calls_.empty() ? 0 : calls_.back().stroke + (goes_on ? 0 : 1);
        h.strength = 0;
        last_stroke_ = stroke;
        calls_.push_back(h);
    }
}

void EnemyBatch::add_push(int what, Vec3 push, Vec3 from_origin) {
    if (what < 0 || what >= EnemyHit::kPushed) return;
    EnemyHit::Push& p = pushes_[size_t(what)];
    p.push = p.push + push;
    p.turn = p.turn + cross(from_origin, push);
}

void EnemyBatch::take(EnemyHit& out) {
    out.calls.swap(calls_);
    calls_.clear();
    for (puppet::Hit& h : out.calls) h.weapon = h.blade = nullptr;
    const auto marks = marks_.marks();
    out.marks.assign(marks.begin(), marks.begin() + std::ptrdiff_t(std::min(marks.size(), kMostMarks)));
    marks_.clear();
    out.on_weapon = std::exchange(on_weapon_, {});
    out.pushes = std::exchange(pushes_, {});
}

// ---- Seen

bool Seen::first(u32 number) {
    if (COOP_MUT("repeats_count_again")) return true;
    const i32 ahead = i32(number - newest_);
    // Far away from all the others: the sender has started anew.
    if (!any_ || ahead >= i32(kWindow) || ahead <= -i32(kWindow)) {
        bits_.fill(0);
        any_ = true;
        newest_ = number;
    } else if (ahead > 0) {
        for (i32 i = 1; i <= ahead; i++) {
            const u32 n = (newest_ + u32(i)) % kWindow;
            bits_[n / 64] &= ~(u64(1) << (n % 64));
        }
        newest_ = number;
    }
    const u32 n = number % kWindow;
    const u64 bit = u64(1) << (n % 64);
    if (bits_[n / 64] & bit) return false;
    bits_[n / 64] |= bit;
    return true;
}

}  // namespace coop::combat
