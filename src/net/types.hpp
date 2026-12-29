// Types of the network layer that the layers above see.
#pragma once

#include <cstddef>

#include "base/types.hpp"

namespace coop::net {

enum class Delivery : u8 {
    Unreliable,         // at most once, in any order, or never
    Sequenced,          // like Unreliable, but never after one that was sent later
    ReliableOrdered,    // once, in the order of sending
    ReliableUnordered,  // once, as soon as it is there
};

/// Largest message for Unreliable and Sequenced.
inline constexpr size_t kMaxUnreliable = 1160;

enum class SendResult : u8 {
    Ok,
    NotConnected,
    TooLarge,
    QueueFull,  // the message was not taken. Reliable: too much is waiting already, this peer will be dropped
};

/// Speeds in bytes per second, headers included.
struct RateLimits {
    double start = 400e3;            // while nothing is known about the path
    double highest = 12e6;
    // For all connections of this machine together. If each insisted on so much, three could never empty the
    // queue in front of a narrow uplink.
    double lowest = 32e3;            // less than this is no game any more
    double live_minimum = 64e3;      // a growing round trip never pushes the speed below this
    double start_burst = 38400;      // bytes that may leave at once after a pause
    double most_in_flight = 153600;  // so that a receiver that stalls for a frame or two does not lose them
};

/// Times in seconds.
struct TransportConfig {
    double silent_after = 3;      // without a sign of life until the other side counts as silent
    double lost_after = 60;       // … until it is given up; an announced silence can make it longer
    double own_outage = 300;      // … at the most, when this machine had no network itself: what it could not hear then says nothing about the other side
    double longest_notice = 600;  // the longest silence that can be announced
    double keep_alive = 0.5;      // at least this often something is sent
    double linger = 3;            // how long a closing connection tries to get its last messages across
    size_t max_message = 1024 * 1024;
    /// Reliable bytes (with 48 more per message, or per 1160 bytes of a large one) that may wait for one
    /// peer. A message more than that and the peer is dropped: he has to join again.
    size_t max_queued = 4 * 1024 * 1024;
    RateLimits rate;
};

struct LinkStats {
    double round_trip = 0;               // seconds, without the time spent waiting for frames
    double loss_out = 0, loss_in = 0;    // share of the datagrams, over the last seconds
    double bytes_out = 0, bytes_in = 0;  // per second, all headers included
    double rate = 0;                     // bytes per second that the path is believed to carry
    double silence = 0;                  // seconds since the last sign of life
    size_t queued = 0;                   // reliable bytes that have not arrived yet
    i64 datagrams_out = 0, datagrams_in = 0;
    i64 resent = 0;                      // reliable units that had to be sent again
};

}  // namespace coop::net
