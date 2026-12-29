#include "game/world/airlock.hpp"

#include "base/mutation.hpp"
#include "game/applying.hpp"

namespace coop::world {

namespace {

constexpr double kWalkOut = 6;    // seconds that somebody has for leaving through the back door
constexpr double kNotCleaned = 5;  // and before he counts as somebody who only stands there
constexpr float kComeIn = 5;      // the front door stays open for others when somebody is inside already
constexpr double kShut = 0.6;     // both doors shut for so long: the game has not noticed him
constexpr float kElsewhere = 8;   // metres in one frame: he has come out of his tube again

}  // namespace

void Airlocks::set_level() {
    gates_.clear();
    for (int i = 0; i < props_.size(); i++)
        if (props_.thing(i).cls == Class::Airlock) {
            Gate g;
            g.thing = i;
            g.doors = port_.doors(i);
            g.cleaned.fill(-1e9);
            gates_.push_back(g);
        }
}

void Airlocks::begin(rep::PeerId self) {
    self_ = self;
    for (Gate& g : gates_) {
        g.known = 0;
        g.front_open = is_open(g.doors.front);
        g.shut = false;
    }
}

bool Airlocks::is_open(int door) const { return door >= 0 && door < props_.size() && props_.thing(door).values[size_t(door::kOpen)].seen != 0; }

u64 Airlocks::my_part(int airlock) const {
    return (port_.inside(airlock) ? airlock::kInside : 0) | (port_.cleaning(airlock) ? airlock::kCleaning : 0);
}

bool Airlocks::blocks(const Gate& g, rep::PeerId p, double now) const {
    const u64 b = bits(props_.thing(g.thing).values[0].truth, p);
    if (b & airlock::kCleaning) return true;
    if (!(b & airlock::kInside)) return false;
    if (g.cleaned[p] < g.came[p]) return now - g.came[p] < kNotCleaned;
    return now - g.cleaned[p] < kWalkOut;
}

bool Airlocks::may_open(int airlock, rep::PeerId who, double now) const {
    if (COOP_MUT("airlock_opens_any_time")) return true;
    for (const Gate& g : gates_)
        if (g.thing == airlock)
            for (rep::PeerId p = 0; p < rep::kMaxPeers; p++)
                if (p != who && blocks(g, p, now)) return false;
    return true;
}

bool Airlocks::may(int door, int which, u64 value, rep::PeerId who, double now) const {
    if (which != door::kOpen) return true;
    // The button that opens the front door closes the back door: both or none.
    for (const Gate& g : gates_)
        if ((door == g.doors.front && value) || (door == g.doors.back && !value)) return may_open(g.thing, who, now);
    return true;
}

void Airlocks::update(double now, Vec3 head) {
    if (distance(head, head_) > kElsewhere) past_ = false;
    head_ = head;
    for (Gate& g : gates_) {
        const u64 all = props_.thing(g.thing).values[0].truth;
        const bool me_inside = port_.inside(g.thing), me_cleaning = port_.cleaning(g.thing);
        for (rep::PeerId p = 0; p < rep::kMaxPeers; p++) {
            const u64 is = bits(all, p), was = bits(g.known, p);
            if ((is & airlock::kInside) && !(was & airlock::kInside)) g.came[p] = now;
            if (!(is & airlock::kCleaning) && (was & airlock::kCleaning)) g.cleaned[p] = now;
            if (p != self_ && (is & airlock::kCleaning) && !(was & airlock::kCleaning) && !me_cleaning) {
                const game::Applying applying;
                port_.show_cleaning(g.thing);
            }
        }
        g.known = all;

        const bool front = is_open(g.doors.front), back = is_open(g.doors.back);
        if (me_inside && front && !g.front_open) port_.wait(g.thing, kComeIn);
        g.front_open = front;
        if (g.me_inside && !me_inside && front != back) past_ = back;
        g.me_inside = me_inside;

        const bool shut = me_inside && !me_cleaning && !front && !back;
        if (shut && !g.shut) g.shut_since = now;
        g.shut = shut;
        if (shut && now - g.shut_since > kShut && !COOP_MUT("left_behind_closed_doors")) {
            port_.clean(g.thing);
            g.shut = false;
        }
    }
}

}  // namespace coop::world
