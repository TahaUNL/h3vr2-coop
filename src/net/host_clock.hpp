// The host's clock, as a client sees it. Every question that is answered tells between which two
// moments of our clock the host's clock showed a certain time; the quickest answer tells it best. It counts
// for many minutes: while somebody uploads beside one of the two machines, every answer is longer on its way
// in one direction only, and what it says is wrong by half of that. Corrections are spread over time, so that
// the host's time runs neither backwards nor in jumps. It jumps only when one of the clocks has stood still.
#pragma once

#include <algorithm>
#include <cmath>

#include "base/mutation.hpp"

namespace coop::net {

class HostClock {
public:
    bool ready() const { return known_; }
    double at(double now) const { return now + offset_; }

    /// The host's clock showed `host` some time between `asked` and `now` on ours.
    void answer(double asked, double host, double now) {
        const double trip = now - asked;
        if (!(trip >= 0) || !std::isfinite(host)) return;
        const double offset = host - (asked + now) / 2;
        // Two answers that cannot both be true: one of the clocks has stood still or was set.
        const bool doubt = known_ && std::fabs(offset - best_offset_) > (trip + best_trip_) / 2 + 0.005 && !COOP_MUT("clock_never_doubts");
        if (known_ && !doubt && trip > best_trip_) return;
        if (doubt || !known_) {
            if (settled_) good_trip_ = best_trip_ + kJump;
            known_ = true;
            settled_ = false;
            age_ = 0;
            offset_ = offset;
        }
        best_trip_ = trip;
        best_offset_ = offset;
    }

    /// `passed` seconds have gone by.
    void advance(double passed) {
        passed = std::max(passed, 0.0);
        const double error = best_offset_ - offset_;
        const bool at_once = (!settled_ && std::fabs(error) > kJump) || COOP_MUT("clock_jumps");
        const double most = at_once ? 1e9 : passed * kPace;
        offset_ += std::clamp(error, -most, most);
        best_trip_ += passed * (COOP_MUT("clock_forgets") ? 100 * kApart : kApart);
        age_ += passed;
        // The first answers after a doubt can be those to old questions that had to wait, each of them better
        // than the one before. So they are followed at once until one is about as quick as was usual before.
        settled_ = settled_ || (age_ > kNew && best_trip_ < good_trip_) || COOP_MUT("clock_trusts_too_soon");
    }

private:
    static constexpr double kPace = 0.02;      // seconds of correction per second
    static constexpr double kJump = 0.1;       // an error this large is corrected at once while the clock is not settled
    static constexpr double kNew = 2;          // seconds
    static constexpr double kApart = 0.0002;   // two clocks run apart: an answer is worth less with every second of its age

    bool known_ = false, settled_ = false;
    double age_ = 0;                           // since the first answer or the last doubt
    double best_trip_ = 0, best_offset_ = 0;
    double good_trip_ = 0.5;                   // an answer as quick as this settles the clock
    double offset_ = 0;
};

}  // namespace coop::net
