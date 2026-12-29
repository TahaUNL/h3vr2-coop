// How fast one connection may send. Finds out how much the path carries: the rate rises as long as it
// is used up and nothing speaks against it, and falls when datagrams begin to queue somewhere (the
// round trip grows) or get lost. What the rate allows is handed out in two purses: `live` for
// unreliable messages, which cannot wait, and `bulk` for reliable ones. While both want to send, each
// gets half; what one leaves over goes to the other.
#pragma once

#include <algorithm>

#include "net/types.hpp"

namespace coop::net {

class RateControl {
public:
    explicit RateControl(const RateLimits& limits) : RateControl(limits, 0, 1) {}

    /// Forgets the path: a new connection, or one that was dead for a while.
    void restart();
    /// So many connections go out through the same uplink, this one included.
    void set_sharers(int connections);

    /// Time passes; `bulk_waits`: reliable units are waiting to be sent.
    void refill(double seconds, bool bulk_waits);
    double live() const { return live_; }
    double bulk() const { return bulk_; }
    /// More than there is may be spent, but not without end: what is missing comes off the next purses.
    void spend_live(double bytes) { live_ = std::max(live_ - bytes, -most_live()); }
    void spend_bulk(double bytes) { bulk_ -= bytes; }
    /// More would have been sent if purse and window had allowed it.
    void was_limited() { limited_ = true; }
    /// Whether reliable units have to wait for what is in flight. Live data counts too, or both together would
    /// flood the path. But it does not wait itself, so it could fill the window for good: a few reliable units
    /// may always be under way.
    bool full(double in_flight, double bulk_in_flight) const;
    double rate() const { return rate_; }

    /// Packet `number` leaves at `now` and nothing else is in flight.
    void begin(double now, u64 number);

    // What came back. First each datagram, then the round trip of the newest, then feedback().
    void arrived(double bytes) {
        arrived_bytes_ += bytes;
        queue_bytes_ += bytes;
        arrived_count_++;
    }
    void lost() { lost_count_++; }
    /// Up to `waited` seconds of the round trip were spent waiting for the frames of the two machines
    /// and not on the way.
    void measured(double now, double round_trip, double waited);
    /// `newest` is the newest packet that arrived, `next` the next one to be sent.
    void feedback(double now, u64 newest, u64 next);

private:
    RateControl(const RateLimits& limits, double now, u64 round_end);
    double most_live() const;
    double window() const;
    void speed_up(double carried);
    void slow_down(double carried, bool by_loss);

    static constexpr double kNone = 1e9;

    RateLimits limits_;
    int sharers_ = 1;
    double rate_ = 0;
    double live_ = 0, bulk_ = 0;
    bool fast_start_ = true;    // double the rate every round
    double ceiling_ = 0;        // what the path carried when it was last full; 0: never seen
    double calm_since_ = 0;

    // A round lasts until something that was sent after its beginning has arrived.
    double round_began_ = 0;
    u64 round_end_ = 1;
    u64 listen_from_ = 0;       // older packets were sent before the last slowing down
    bool limited_ = false, last_limited_ = false;  // in this round, in the one before
    double arrived_bytes_ = 0;
    double last_bytes_ = 0, last_seconds_ = 0;  // of the round before
    double carried_ = 0;        // bytes per second in the better one of the last two rounds

    double last_round_trip_ = -1, jitter_ = 0;  // jitter: how far neighbouring measurements lie apart
    int queued_in_a_row_ = 0;   // measurements that show a queue: the path is busy all the time …
    double queue_since_ = 0, queue_bytes_ = 0;  // … since then, and carried this much
    double queue_seen_ = -1e9;  // when a measurement showed one the last time
    int arrived_count_ = 0, lost_count_ = 0;
    double usual_loss_ = 0;     // what is lost even when this side sends less
    double base_ = kNone, next_base_ = kNone, base_since_ = 0;  // least round trip of the last 10 to 20 seconds
};

}  // namespace coop::net
