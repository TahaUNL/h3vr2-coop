#include "game/led/law.hpp"

#include <algorithm>
#include <cmath>

#include "base/mutation.hpp"

namespace coop::led {

namespace {

constexpr float kLetsGo = 0.5f;   // seconds in which it goes over from the way of the place to that of his legs
constexpr float kSoft = 0.03f;    // metres: what is touched does not count without end
constexpr float kTiny = 1e-6f;    // who is at the edge counts when nobody else is there

Vec3 clamped(Vec3 v, Vec3 half) { return {std::clamp(v.x, -half.x, half.x), std::clamp(v.y, -half.y, half.y), std::clamp(v.z, -half.z, half.z)}; }

/// No more than `most` away from `was`.
Vec3 within(Vec3 was, Vec3 to, float most) {
    const Vec3 more = to - was;
    const float much = length(more);
    return much > most ? was + more * (most / much) : to;
}

/// Where a place on this link will be when the step is over, for the thing gets there at the same time.
Vec3 soon(const Pose& link, const Moves& moves, Vec3 at, float dt) {
    const Vec3 arm = link.q * at;
    return link.p + arm + (moves.velocity + cross(moves.spin, arm)) * (COOP_MUT("it_is_a_step_behind") ? 0 : dt);
}

}  // namespace

Place nearest(const Stand& he, const Pose& thing, std::span<const Box> boxes) {
    static constexpr Box kMiddle{};
    if (boxes.empty()) boxes = {&kMiddle, 1};
    Place best;
    for (int link = 0; link < kLinks; link++) {
        if (he.gone[size_t(link)]) continue;
        const Pose of_thing = relative(thing, he.links[size_t(link)]);  // the link in the space of the thing
        for (const Box& b : boxes) {
            // A gun has twenty of them: what is further away than the nearest up to now, however it is turned, is not looked at.
            if (best.link >= 0) {
                const float least = best.gap + puppet::kLinkRadius + puppet::kLinkCore + (COOP_MUT("long_things_are_far_away") ? 0 : length(b.half));
                if (least > 0 && length_sq(of_thing.p - b.at.p) > least * least) continue;
            }
            const Pose in_box = relative(b.at, of_thing), in_link = inverse(in_box);
            // His axis runs through the box or past it, and how far it is from the box has one lowest place.
            const Vec3 middle = in_box.p, along = in_box.q * Vec3{0, 1, 0};
            const auto leaves = [&](float t) {
                const Vec3 p = middle + along * t;
                return dot(p - clamped(p, b.half), along);  // less than 0: it still comes nearer
            };
            float low = -puppet::kLinkCore, high = puppet::kLinkCore;
            if (leaves(low) >= 0) high = low;
            else if (leaves(high) <= 0) low = high;
            for (int i = 0; i < 10 && low < high; i++) (leaves((low + high) / 2) < 0 ? low : high) = (low + high) / 2;
            const Vec3 axis{0, (low + high) / 2, 0}, skin = in_link.point(clamped(in_box.point(axis), b.half));
            const Vec3 out = skin - axis;
            const float far_ = length(out), gap = far_ - puppet::kLinkRadius;
            if (best.link >= 0 && gap >= best.gap) continue;
            best = {link, gap > 0 ? axis + out * (puppet::kLinkRadius / far_) : skin, gap};
        }
    }
    return best;
}

Moves pull(const Pose& is, const Moves& now, const Pose& wanted, const Hold& hold, float dt, Vec3 grip) {
    if (!(dt > 0)) return now;
    const Vec3 turn = rotation_vector(wanted.q * inverse(is.q));
    const float gently = hold.gently ? std::min(2 * length(turn) * kRadToDeg, 1.0f) : 1, quick = hold.responsiveness;
    if (COOP_MUT("its_origin_is_brought_to_its_place")) grip = {};
    return {within(now.velocity, (wanted.point(grip) - is.point(grip)) * (quick / dt), hold.force * dt), within(now.spin, turn * (quick * quick * gently / dt), hold.torque * dt)};
}

Law::Him* Law::find(rep::EntityId who) {
    const auto h = std::ranges::find(them_, who, &Him::who);
    return h != them_.end() ? &*h : nullptr;
}

Law::Him& Law::known(rep::EntityId who) {
    if (Him* h = find(who)) return *h;
    // A new one takes the place of whoever has been away for longest. There is always one who is away: no more are near than there are places.
    Him& h = COOP_MUT("anybody_makes_room_for_a_new_one") ? them_[size_t(who) % them_.size()] : *std::ranges::min_element(them_, {}, &Him::near);
    h = {};
    h.who = who, h.near = steps_;
    return h;
}

bool Law::has_met(rep::EntityId who) const {
    return std::any_of(them_.begin(), them_.end(), [&](const Him& h) { return h.who == who && h.met; });
}

float Law::another_way(rep::EntityId who) const {
    const auto h = std::ranges::find(them_, who, &Him::who);
    return h != them_.end() && h->near == steps_ && steps_ > 0 ? distance(h->way, aside_) : 1e9f;
}

/// The nearest counts most, and most of all he to whom it comes nearer: of two of whom one runs it is the one who is struck that matters.
float Law::weight(Him& h, const Near& n, float gap, bool in_somebody, float dt) const {
    const float closing = h.asked ? (h.gap - gap) / dt : 0;
    h.gap = gap, h.asked = true;
    h.closing += (closing - h.closing) * 0.5f;
    if (in_somebody && !COOP_MUT("a_blade_in_one_heeds_the_others")) return n.in ? 1.0f : 0.0f;
    const float near_ = std::max(gap, 0.0f) + kSoft;
    const float towards = COOP_MUT("it_does_not_matter_who_comes_nearer") ? 1.0f : std::clamp(0.5f + h.closing / 2, 0.05f, 1.0f);
    return std::max(1 / (near_ * near_) - 1 / (kNear * kNear), kTiny) * towards;
}

std::optional<Wish::Leap> Law::leap(const Wish& w) {
    const u8 leaps = u8(w.leaps - leaps_);
    if (!begun_ || leaps == 0 || COOP_MUT("a_leap_is_a_way")) return {};
    leaps_ = w.leaps;
    if (w.leap && (leaps == 1 || COOP_MUT("two_leaps_are_one"))) return Wish::Leap{{w.leap->from.p + aside_, w.leap->from.q}, {w.leap->to.p + aside_, w.leap->to.q}};
    return Wish::Leap{wanted_, {w.place.p + aside_, w.place.q}};  // what has said it is lost, or there was another one before it: from where it was wanted last
}

Pose Law::step(const Wish& w, std::span<const Box> boxes, std::span<const Near> near_, float dt) {
    // He is somewhere else by now, and leap() has not been asked yet. What has left his hand by then has left it there.
    if (begun_ && w.leaps != leaps_ && (w.held || COOP_MUT("he_throws_from_where_he_was"))) return wanted_;
    const bool in_somebody = std::any_of(near_.begin(), near_.end(), [](const Near& n) { return n.in; });
    Vec3 sum;
    float weights = 0;
    Quat turned;
    near_ = near_.first(std::min(near_.size(), COOP_MUT("one_enemy_at_a_time") ? size_t(1) : kMostNear));
    steps_++;
    for (const Near& n : near_)
        if (Him* h = find(n.who)) h->near = steps_;
    for (const Near& n : near_) {
        const Stand then = n.record->then(w.saw), &now = n.record->newest();
        const Place place = nearest(then, w.place, boxes);
        if (place.link < 0) continue;
        Him& he = known(n.who);
        // While a blade is in him the game lets the two pass through each other, and nothing touches him.
        if (!COOP_MUT("the_hand_goes_with_him")) he.met |= n.touched || (n.in && !COOP_MUT("a_blade_in_him_has_not_met_him"));
        const size_t link = size_t(place.link);
        if (!he.met) {
            he.way = soon(now.links[link], n.links[link], place.at, dt) - then.links[link].point(place.at);
        } else {
            Vec3 legs;
            if (!now.limp || COOP_MUT("limp_legs_walk")) legs = now.legs - then.legs + (COOP_MUT("legs_are_a_step_behind") ? Vec3{} : now.legs - n.record->last().legs);
            if (!COOP_MUT("legs_climb")) legs.y = 0;
            he.way += (legs - he.way) * (COOP_MUT("it_lets_go_at_once") ? 1.0f : std::min(dt / kLetsGo, 1.0f));
        }
        const float counts = weight(he, n, place.gap, in_somebody, dt);
        sum += he.way * counts;
        weights += counts;
        if (COOP_MUT("the_weapon_turns_with_him")) turned = now.links[link].q * inverse(then.links[link].q);
    }
    aside_ = weights > 0 && !COOP_MUT("the_hand_is_in_the_world") ? sum / weights : Vec3{};

    wanted_ = {w.place.p + aside_, normalized(turned * w.place.q)};
    leaps_ = w.leaps, begun_ = true;
    return wanted_;
}

}  // namespace coop::led
