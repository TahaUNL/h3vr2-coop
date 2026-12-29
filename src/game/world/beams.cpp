#include "game/world/beams.hpp"

#include <algorithm>
#include <cmath>

#include "base/hash.hpp"
#include "base/math.hpp"
#include "base/mutation.hpp"

namespace coop::world {

namespace {
constexpr float kFaster = 1.2f;  // than the game moves it, to catch up. Frames are not as even as the clock either
}

float beam_at(u64 row, int beam, float speed, double host_time) {
    const double start = double(Digest().add(row).add(u64(beam)).value() >> 32) / double(1ull << 32);
    const double there_and_back = std::fmod(host_time * double(speed) / 2 + start, 1.0) * 2;
    return float(there_and_back < 1 ? there_and_back : 2 - there_and_back);
}

float slide(float from, float to, float way) {
    const float most = COOP_MUT("beams_jump") ? 1 : way * kFaster;
    return from + clamp(to - from, -most, most);
}

}  // namespace coop::world
