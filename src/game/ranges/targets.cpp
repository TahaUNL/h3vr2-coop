#include "game/ranges/targets.hpp"

#include <algorithm>
#include <array>
#include <tuple>

#include "base/log.hpp"
#include "base/mutation.hpp"
#include "game/applying.hpp"

namespace coop::ranges {

namespace {

/// The place after the next hit: from where the scene has put it to the second of its list, then round and round.
u8 next_place(u8 place, u8 places) { return place == 0 ? u8(places > 1 ? 2 : 1) : u8(place % places + 1); }

/// How often each zone is among the best two.
struct Zones {
    std::array<int, 4> n{};
    explicit Zones(u8 code) {
        n[code & 3]++;
        n[(code >> 2) & 3]++;
    }
    u8 best() const {
        int found[2] = {}, count = 0;
        for (int zone = 1; zone < 4; zone++)
            for (int i = 0; i < n[size_t(zone)] && count < 2; i++) found[count++] = zone;
        return zones(found[0], found[1]);
    }
};

const char* name(Class c) {
    static const char* const names[] = {"steel target", "paper target", "scored target", "target that falls", "forbidden target"};
    return names[size_t(c)];
}

}  // namespace

// ---- what a hit does

void difference(Class cls, const Look& from, const Look& to, std::vector<Act>& out) {
    using What = Act::What;
    switch (cls) {
        case Class::Steel:
        case Class::Falls:
            if (from.place != to.place) out.push_back({.what = What::Step, .from = from.place, .to = to.place});
            break;
        case Class::Paper: {
            if (from.place != to.place) out.push_back({.what = What::Rail, .to = to.place});
            // The old holes, without the first few when the sheet was full, and new ones behind them. Or it was wiped.
            int gone = 0;
            const auto rest_is_there = [&] {
                const int left = from.count - gone;
                return left <= to.count && std::equal(from.holes.begin() + gone, from.holes.begin() + from.count, to.holes.begin());
            };
            while (gone < from.count && !rest_is_there()) gone++;
            const bool pushed_out = gone == 0 || (to.count == Look::kHoles && gone < from.count);
            if (!pushed_out) {
                out.push_back({.what = What::Clear});
                gone = from.count;
            }
            for (int i = from.count - gone; i < to.count; i++) out.push_back({.what = What::Hole, .hole = to.holes[size_t(i)]});
            break;
        }
        case Class::Scored: {
            Zones added(to.place);
            const Zones before(from.place);
            for (size_t zone = 1; zone < 4; zone++) added.n[zone] = std::max(added.n[zone] - before.n[zone], 0);
            if (const u8 hit = added.best()) out.push_back({.what = What::Zones, .to = hit});
            break;
        }
        case Class::Forbidden:
            if (to.place > from.place) out.push_back({.what = What::More, .to = u8(to.place - from.place)});
            break;
    }
}

bool apply(Class cls, u8 places, const Act& act, Look& look) {
    const Look before = look;
    switch (act.what) {
        case Act::What::Step:
            // Somebody else was quicker: he has hit this one, and it is not there any more.
            if ((cls != Class::Steel && cls != Class::Falls) || (act.from != look.place && !COOP_MUT("hits_a_target_that_is_gone")) || act.to == 0 || act.to > places) return false;
            look.place = act.to;
            break;
        case Act::What::Rail:
            if (cls != Class::Paper || act.to > places) return false;
            look.place = act.to;
            break;
        case Act::What::Hole:
            if (cls != Class::Paper) return false;
            look.add(act.hole);
            return true;
        case Act::What::Clear:
            if (cls != Class::Paper) return false;
            look.count = 0;
            break;
        case Act::What::Zones: {
            if (cls != Class::Scored || act.to > zones(3, 3)) return false;
            Zones all(look.place);
            const Zones added(act.to);
            for (size_t zone = 1; zone < 4; zone++) all.n[zone] += added.n[zone];
            look.place = COOP_MUT("last_hit_counts") ? act.to : std::min(all.best(), places);
            break;
        }
        case Act::What::More:
            if (cls != Class::Forbidden) return false;
            look.place = COOP_MUT("forbidden_counts_once") ? u8(1) : u8(std::min(look.place + act.to, 255));
            break;
        case Act::What::Timed:
        case Act::What::Shots:
        case Act::What::Post:
        case Act::What::End: return false;
    }
    return !(look == before);
}

// ---- the scene

void Targets::set_scene(std::vector<Found> found) {
    std::vector<int> order(found.size());
    for (size_t i = 0; i < order.size(); i++) order[i] = int(i);
    // The same scene on another machine: the same names. Where two have the same one their places tell them apart.
    const auto key = [&](int i) {
        const Found& f = found[size_t(i)];
        return std::tie(f.cls, f.path, f.at.x, f.at.z, f.at.y);
    };
    std::sort(order.begin(), order.end(), [&](int a, int b) { return key(a) < key(b); });
    if (order.size() > size_t(kMostTargets)) {
        COOP_WARN("ranges: the scene has %d targets, %d of them are shared", int(order.size()), kMostTargets);
        order.resize(size_t(kMostTargets));
    }
    take(found, order);
    course_ = 0;
}

void Targets::set_course(std::vector<Found> found, u32 number) {
    std::vector<int> order(std::min(found.size(), size_t(kMostTargets)));
    for (size_t i = 0; i < order.size(); i++) order[i] = int(i);
    take(found, order);
    course_ = number;
}

void Targets::take(const std::vector<Found>& found, const std::vector<int>& order) {
    clear();
    for (int i : order) {
        const Found& f = found[size_t(i)];
        spots_.push_back({.number = i, .cls = f.cls, .places = f.places, .built = f.look, .seen = f.look, .truth = f.look});
    }
    followed_ = false;
}

void Targets::forget() {
    for (Spot& s : spots_) {
        s.truth = s.built;
        s.asked = {};
        s.stuck = false;
    }
    followed_ = false;
}

/// How it looks now. What has fallen in a course is down until the next attempt: steel hangs on a hinge, and can swing at the very
/// angle at which it counts as down.
bool Targets::read(const Spot& s, Look& look, bool swings) {
    if (!port_.read(s.number, look)) return false;
    if (s.cls == Class::Falls && !swings) look.place = std::max(look.place, s.seen.place);
    return true;
}

void Targets::look(double now, Outbox* mine) {
    for (Spot& s : spots_) {
        Look look = s.seen;
        if (!read(s, look, COOP_MUT("steel_that_swings_stands_again")) || look == s.seen) continue;
        // Before he has caught up with the host nobody can have hit anything: he was alone then.
        if (mine && (followed_ || COOP_MUT("leftovers_are_news"))) {
            acts_.clear();
            difference(s.cls, s.seen, look, acts_);
            for (Act& a : acts_) {
                a.target = u8(&s - spots_.data());
                a.course = course_ != 0;
                a.run = course_;
                s.asked.ask(mine->add(a), now);
            }
        }
        s.seen = look;
        s.stuck = false;
    }
}

// ---- host

bool Targets::act(const Act& a) {
    if (a.target >= spots_.size()) return false;
    Spot& s = spots_[a.target];
    Look look = s.seen;
    if (!read(s, look, COOP_MUT("steel_counts_twice")) || !apply(s.cls, s.places, a, look)) return false;
    const game::Applying others;
    port_.show(s.number, look, true);
    return true;
}

Bytes Targets::value(const Spot& s) {
    bytes_.clear();
    if (s.seen == s.built) return {};
    Writer w(bytes_);
    w.u8(u8(s.cls));
    write(w, s.seen);
    return bytes_;
}

// ---- guest

void Targets::told(int target, Bytes value) {
    if (target < 0 || target >= size()) {
        if (!value.empty()) COOP_WARN("ranges: the host speaks of a target that is not here (%d of %d)", target, size());
        return;
    }
    Spot& s = spots_[size_t(target)];
    Look look = s.built;
    if (!value.empty()) {
        Reader r(value);
        const Class cls = r.enumeration(Class::Forbidden);
        look = read_look(r);
        if (!r.done() || cls != s.cls) {
            COOP_WARN("ranges: what the host says about %s %d makes no sense", name(s.cls), target);
            return;
        }
    }
    if (look == s.truth) return;
    s.truth = look;
    s.stuck = false;
}

void Targets::answered(u32 number) {
    if (COOP_MUT("answers_are_not_heard")) return;
    for (Spot& s : spots_) s.asked.answered(number);
}

void Targets::follow(double now, bool silent) {
    for (Spot& s : spots_) {
        const bool waiting = s.asked.waiting(now, silent) && !COOP_MUT("own_hit_jumps_back");
        if (waiting || s.stuck || s.seen == s.truth) continue;
        // One hit more than here: it happens before his eyes. Anything else has happened while he was not looking.
        const bool hit = (followed_ || COOP_MUT("old_hits_are_heard")) && (s.cls != Class::Steel || s.truth.place == next_place(s.seen.place, s.places));
        const game::Applying others;
        port_.show(s.number, s.truth, hit);
        Look now_shown = s.truth;
        if (port_.read(s.number, now_shown)) s.seen = now_shown;
        if (s.seen == s.truth) continue;
        s.stuck = true;
        COOP_WARN("ranges: %s %d stays at %d with %d holes, the host has %d with %d", name(s.cls), int(&s - spots_.data()), int(s.seen.place),
                  int(s.seen.count), int(s.truth.place), int(s.truth.count));
    }
    followed_ = true;
}

bool Targets::at_rest() const {
    return std::all_of(spots_.begin(), spots_.end(), [](const Spot& s) { return s.asked.message == 0 && s.seen == s.truth; });
}

}  // namespace coop::ranges
