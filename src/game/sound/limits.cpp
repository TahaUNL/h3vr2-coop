#include "game/sound/limits.hpp"

#include <algorithm>
#include <cmath>

#include "base/hash.hpp"
#include "base/mutation.hpp"

namespace coop::sound {

bool Bucket::take(double now) {
    left_ = std::min(per_second_, left_ + std::max(now - at_, 0.0) * per_second_);
    at_ = now;
    if (left_ < 1) return false;
    left_ -= 1;
    return true;
}

namespace {
/// Every voice is one event: only with what it says is it the same sound.
u64 key(const std::string& line) { return line.empty() ? 0 : hash64({reinterpret_cast<const u8*>(line.data()), line.size()}); }
}  // namespace

// ---- Limits

bool Limits::too_soon(const Sound& s, double now) {
    std::erase_if(last_, [&](const Last& l) { return now - l.at >= kSameAgain; });
    const u64 line = key(s.line);
    for (const Last& l : last_)
        if (l.event == s.event && l.line == line && l.from == s.from && l.part == s.part && (s.from != rep::kNoEntity || distance(l.place, s.at) < Memory::kSamePlace)) return true;
    last_.push_back({s.event, line, s.from, s.part, s.at, now});
    return false;
}

bool Limits::too_many_clashes(const Sound& s, double now) {
    // A bucket that has had a second to fill is as good as a new one.
    std::erase_if(things_, [&](const Thing& t) { return now - t.at > 1; });
    auto thing = std::find_if(things_.begin(), things_.end(), [&](const Thing& t) { return t.id == s.from; });
    if (thing == things_.end()) thing = things_.insert(things_.end(), Thing{s.from, Bucket(kClashesOfOne), now});
    thing->at = now;
    return !thing->bucket.take(now) || !clashes_.take(now);
}

size_t Limits::thin_out(std::vector<Sound>& sounds, double now) {
    if (sounds.empty() || COOP_MUT("no_limits")) return 0;
    const size_t before = sounds.size();
    std::erase_if(sounds, [&](const Sound& s) { return too_soon(s, now) || (s.clash && too_many_clashes(s, now)); });

    const size_t lately = size_t(std::count_if(told_.begin(), told_.end(), [&](double t) { return t > 0 && now - t < kAtOnce; }));
    const size_t room = kMostAtOnce - lately;
    if (sounds.size() > room) sounds.erase(sounds.begin(), sounds.end() - std::ptrdiff_t(room));
    for (size_t i = 0; i < sounds.size(); i++) {
        told_[next_] = now;
        next_ = (next_ + 1) % told_.size();
    }
    return before - sounds.size();
}

// ---- Memory

void Memory::note(const Sound& s, double time, rep::PeerId by) {
    std::erase_if(heard_, [&](const Heard& h) { return time - h.time > 2 * kSameTime; });
    const bool pair = s.clash && s.impact.with != rep::kNoEntity;
    heard_.push_back({s.event, key(s.line), s.at, pair ? s.from : rep::kNoEntity, pair ? s.impact.with : rep::kNoEntity, time, by});
}

bool Memory::knows(const Sound& s, double time, rep::PeerId by) const {
    if (COOP_MUT("two_owners_two_sounds")) return false;
    const int row = table_.find(s.event);
    const u16 roles = row >= 0 ? table_[row].roles : u16(0);
    const bool hit = (roles & kImpact) != 0 && !COOP_MUT("bullets_hit_twice");
    const bool everybody_has_it = hit || ((roles & (kWorked | kLevel | kMind)) != 0 && (roles & (kHandling | kBlow)) == 0);
    const float near = hit ? kSameHit : kSamePlace;
    const u64 line = key(s.line);
    return std::any_of(heard_.begin(), heard_.end(), [&](const Heard& h) {
        if (h.by == by || std::fabs(h.time - time) > kSameTime) return false;
        const bool same_pair = s.clash && h.one != rep::kNoEntity &&
                               ((h.one == s.from && h.other == s.impact.with) || (h.one == s.impact.with && h.other == s.from));
        return same_pair || (everybody_has_it && h.event == s.event && h.line == line && distance(h.at, s.at) < near);
    });
}

}  // namespace coop::sound
