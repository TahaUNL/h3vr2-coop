// Where an enemy has stood during the last second. A guest strikes at what he saw a tenth of a second ago; the host knows what that was, so
// nobody has to send it.
#pragma once

#include <algorithm>
#include <array>

#include "base/math.hpp"
#include "base/mutation.hpp"
#include "base/types.hpp"
#include "game/puppet/figure.hpp"

namespace coop::led {

using puppet::kLinks;
using puppet::Links;

/// One moment of him.
struct Stand {
    /// The moment of the host's clock at which the others were shown him like that, for by it a guest says what he saw. They are shown him at the end
    /// of a frame, so before the first step of the next one this is the host_time() of the frame before. Between two steps of one frame that
    /// clock stands still, and nobody is shown him: the same time again.
    double time = 0;
    Links links{};                 // world
    std::array<bool, kLinks> gone{};  // burst
    Vec3 legs;                     // the root of the game's Sosig: only his own legs move it
    bool limp = false;             // down or dead: he does not walk
};

class Record {
public:
    static constexpr double kKept = 1;  // seconds

    /// Before every step of the physics. He may have been put somewhere else: `anew` forgets what was before, and so does a clock that begins anew.
    void add(const Stand& s, bool anew = false) {
        if (count_ > 0 && (COOP_MUT("a_frame_has_one_step") ? s.time <= at(count_ - 1).time : s.time < at(count_ - 1).time - kPutRight)) anew = true;
        if (anew) count_ = 0;
        last_ = count_ > 0 ? now_ : s;
        now_ = s;
        if (count_ > 0 && s.time <= at(count_ - 1).time) return;  // the others have not been shown this one
        if (count_ == kRoom) first_ = (first_ + 1) % kRoom, count_--;
        at(count_++) = s;
    }
    void clear() { count_ = 0; }
    bool empty() const { return count_ == 0; }
    /// How he stands before the step that comes.
    const Stand& newest() const { return now_; }
    /// The same a step earlier; the newest when there is none.
    const Stand& last() const { return last_; }

    /// Between two steps he was between the two. Of what is longer ago than is kept the oldest is the best that is known.
    Stand then(double time) const {
        if (time <= at(0).time) return at(0);
        int low = 0, high = count_ - 1;
        if (time >= at(high).time) return at(high);
        while (high - low > 1) (at((low + high) / 2).time <= time ? low : high) = (low + high) / 2;
        const Stand &a = at(low), &b = at(high);
        const float u = float((time - a.time) / (b.time - a.time));
        Stand s = b;
        s.time = time;
        for (size_t i = 0; i < size_t(kLinks); i++) s.links[i] = lerp(a.links[i], b.links[i], u);
        s.legs = lerp(a.legs, b.legs, u);
        return s;
    }

private:
    static constexpr int kRoom = int(kKept * 120) + 2;  // the quickest headset
    static constexpr double kPutRight = 0.1;  // by so little a clock can be put right
    Stand& at(int i) { return ring_[size_t((first_ + i) % kRoom)]; }
    const Stand& at(int i) const { return ring_[size_t((first_ + i) % kRoom)]; }

    std::array<Stand, size_t(kRoom)> ring_{};  // as he was shown
    Stand now_, last_;
    int first_ = 0, count_ = 0;
};

}  // namespace coop::led
