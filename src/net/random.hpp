// Seedable random numbers: connection tokens, the simulated network, tests. Not for secrets.
#pragma once

#include <random>

#include "base/hash.hpp"
#include "base/types.hpp"

namespace coop::net {

class Random {
public:
    explicit Random(u64 seed) : state_(seed) {}

    u64 next() { return mix64(state_ += 0x9E3779B97F4A7C15ull); }
    /// 0 <= x < 1
    double unit() { return double(next() >> 11) * 0x1p-53; }
    double between(double lo, double hi) { return lo + (hi - lo) * unit(); }
    /// 0 <= n < count; count > 0
    int below(int count) { return int(next() % u64(count)); }
    bool chance(double probability) { return unit() < probability; }

private:
    u64 state_;
};

/// A seed from the operating system.
inline u64 random_seed() {
    std::random_device device;
    return mix64(u64(device()) << 32 | device());
}

}  // namespace coop::net
