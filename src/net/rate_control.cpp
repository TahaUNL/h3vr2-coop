#include "net/rate_control.hpp"

#include <cmath>

#include "base/mutation.hpp"

namespace coop::net {

namespace {
constexpr double kPurseSeconds = 0.06;   // what may be saved up; a frame can be this late
constexpr double kTwoDatagrams = 2456;
constexpr double kSmallestWindow = 3 * kTwoDatagrams;
constexpr double kBasePeriod = 10;       // seconds
constexpr double kCalmPeriod = 10;       // without trouble for this long: try big steps again
constexpr int kEnoughForLoss = 100;      // datagrams before their loss says anything
constexpr double kTooMuchLoss = 0.15;    // … or this much more than usual:
constexpr double kMoreThanUsual = 0.10;
constexpr double kQueueSeconds = 0.010;
constexpr int kQueuedInARow = 3;         // one late answer is only jitter
constexpr double kQueuedFor = 0.05;      // seconds; shorter is too short to measure what the path carries
constexpr double kFrameSlack = 0.04;     // usual waiting for frames and for a late acknowledgement …
constexpr double kFrameJitter = 0.008;   // … and how much it varies
}  // namespace

void RateControl::restart() {
    const double now = round_began_;
    const u64 end = round_end_;
    const int sharers = sharers_;
    *this = RateControl(limits_, now, end);
    sharers_ = sharers;
}

void RateControl::set_sharers(int connections) { sharers_ = COOP_MUT("everybody_has_his_own_minimum") ? 1 : connections; }

RateControl::RateControl(const RateLimits& limits, double now, u64 round_end)
    : limits_(limits), rate_(limits.start), live_(limits.start * kPurseSeconds), bulk_(limits.start_burst), calm_since_(now),
      round_began_(now), round_end_(round_end), base_since_(now) {}

double RateControl::window() const {
    if (base_ == kNone) return limits_.start_burst;
    const double round_trip = base_ + kFrameSlack + 3 * std::max(0.0, jitter_ - kFrameJitter);
    // While the rate still doubles, it is ahead of what is known to arrive; then the window goes by that.
    if (fast_start_) return std::clamp(1.5 * carried_ * round_trip, limits_.start_burst, limits_.most_in_flight);
    return std::clamp(rate_ * round_trip, kSmallestWindow, limits_.most_in_flight);
}

bool RateControl::full(double in_flight, double bulk_in_flight) const {
    return in_flight >= window() && (bulk_in_flight >= kSmallestWindow || COOP_MUT("live_data_fills_the_window"));
}

double RateControl::most_live() const { return std::max(kTwoDatagrams, rate_ * kPurseSeconds); }

void RateControl::refill(double seconds, bool bulk_waits) {
    const double most_bulk = std::clamp(rate_ * kPurseSeconds, limits_.start_burst, limits_.most_in_flight);
    const double fresh = rate_ * seconds;
    const double for_bulk = bulk_waits ? fresh / 2 : 0;
    live_ += fresh - for_bulk;
    const double left_over = std::max(0.0, live_ - most_live());
    live_ -= left_over;
    bulk_ = std::min(bulk_ + for_bulk + left_over, most_bulk);
}

void RateControl::begin(double now, u64 number) {
    round_began_ = now;
    round_end_ = number;
    arrived_bytes_ = last_bytes_ = last_seconds_ = 0;
}

void RateControl::measured(double now, double round_trip, double waited) {
    next_base_ = std::min(next_base_, round_trip);
    base_ = std::min(base_, round_trip);
    // A queue grows and shrinks slowly; what jumps from one datagram to the next is not one.
    if (last_round_trip_ >= 0) jitter_ += (std::fabs(round_trip - last_round_trip_) - jitter_) / 16;
    last_round_trip_ = round_trip;
    const double usual = COOP_MUT("jitter_is_a_queue") ? 0 : 1.5 * jitter_;
    const bool queued = round_trip - waited - base_ > std::max(kQueueSeconds, base_ * 0.1) + usual;
    queued_in_a_row_ = queued && !COOP_MUT("rate_ignores_delay") ? queued_in_a_row_ + 1 : 0;
    if (queued_in_a_row_ > 0) queue_seen_ = now;
    if (queued_in_a_row_ == 1) {
        queue_since_ = now;
        queue_bytes_ = 0;
    }
}

void RateControl::feedback(double now, u64 newest, u64 next) {
    bool queues = false, loses = false;
    if (newest >= listen_from_) {
        queues = queued_in_a_row_ >= kQueuedInARow && now - queue_since_ >= kQueuedFor;
        if (arrived_count_ + lost_count_ >= kEnoughForLoss) {
            const double loss = double(lost_count_) / (arrived_count_ + lost_count_);
            loses = loss > std::max(kTooMuchLoss, usual_loss_ + kMoreThanUsual) && !COOP_MUT("rate_ignores_loss");
            const bool ours = !(limited_ || last_limited_) || now - queue_seen_ < 1;  // may come from too much traffic
            if (!ours || loss < usual_loss_) usual_loss_ += (loss - usual_loss_) / 2;
            arrived_count_ = lost_count_ = 0;
        }
    }
    const bool full = queues || loses;
    if (!full && newest < round_end_) return;

    const double seconds = now - round_began_;
    const double carried = (arrived_bytes_ + last_bytes_) / std::max(seconds + last_seconds_, 0.001);
    if (full) {
        slow_down(queues ? queue_bytes_ / (now - queue_since_) : carried, loses);
        listen_from_ = next;
        queued_in_a_row_ = 0;
        calm_since_ = now;
    } else {
        speed_up(seconds > 0 ? arrived_bytes_ / seconds : carried);
        if (now - calm_since_ > kCalmPeriod) fast_start_ = true;
    }
    rate_ = std::min(std::max(rate_, limits_.lowest / sharers_), limits_.highest);
    if (seconds > 0) carried_ = std::max(arrived_bytes_ / seconds, last_seconds_ > 0 ? last_bytes_ / last_seconds_ : 0.0);
    last_bytes_ = arrived_bytes_;
    last_seconds_ = seconds;
    last_limited_ = limited_;
    arrived_bytes_ = 0;
    limited_ = false;
    round_began_ = now;
    round_end_ = next;

    if (now - base_since_ > kBasePeriod) {
        base_ = next_base_;
        next_base_ = kNone;
        base_since_ = now;
    }
}

void RateControl::speed_up(double carried) {
    if (!limited_) {
        if (rate_ < limits_.start) rate_ += (limits_.start - rate_) * 0.1;
    } else if (fast_start_) {
        rate_ = std::max(rate_, std::clamp(rate_ * 2, carried * 2, carried * 3));
    } else {
        // Carefully around the point where it was full the last time, and never far beyond what arrives.
        const bool near_ceiling = rate_ > 0.9 * ceiling_ && rate_ < 1.25 * ceiling_;
        rate_ = std::clamp(rate_ * (near_ceiling ? 1.05 : 1.25), rate_, std::max(rate_, carried * 1.25 / (1 - usual_loss_)));
    }
}

void RateControl::slow_down(double carried, bool by_loss) {
    double slower;
    if (limited_ || last_limited_) {
        ceiling_ = carried;
        slower = std::clamp(carried * 0.85, rate_ * 0.2, rate_ * 0.95);
    } else {  // this connection alone does not fill the path
        slower = rate_ * (by_loss ? 0.5 : 0.9);
    }
    if (!by_loss) slower = std::max(slower, std::min(rate_, limits_.live_minimum / sharers_));
    rate_ = slower;
    fast_start_ = false;
}

}  // namespace coop::net
