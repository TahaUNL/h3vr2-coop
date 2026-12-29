// 64-bit hashes for digests and for checking datagrams. The same input gives the same value on
// every platform. Not for secrets.
#pragma once

#include "base/types.hpp"

namespace coop {

/// XXH64 of the bytes.
u64 hash64(Bytes data, u64 seed = 0);

/// Spreads a number over all 64 bits. Different inputs give different outputs.
constexpr u64 mix64(u64 v) {
    v = (v ^ (v >> 30)) * 0xBF58476D1CE4E5B9ull;
    v = (v ^ (v >> 27)) * 0x94D049BB133111EBull;
    return v ^ (v >> 31);
}

/// Hash of a sequence of values; the order counts. For a set whose order differs between machines
/// add up the digests of its members instead.
class Digest {
public:
    constexpr Digest& add(u64 value) {
        state_ = mix64((state_ ^ value) + 0x9E3779B97F4A7C15ull);
        return *this;
    }
    Digest& add(Bytes data) { return add(hash64(data)); }
    constexpr u64 value() const { return state_; }

private:
    u64 state_ = 0;
};

}  // namespace coop
