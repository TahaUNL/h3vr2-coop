#include <bit>

#include "base/hash.hpp"
#include "base/mutation.hpp"
#include "game/sound/sound.hpp"

namespace coop::sound {

namespace {
constexpr float kBears = 3;                      // SosigBody.voiceLinePainDamageThreshold, of the hundred of a limb
constexpr float kShortest = 0.6f, kLongest = 1.5f;  // seconds: SosigVoiceLine.globalCooldown of its cries is 1, and the dice make this of it
}  // namespace

bool Cries::hurt(float lost, double now) {
    const bool always = COOP_MUT("cries_at_every_pellet");
    if (lost > 0) bears_ += lost;
    if (bears_ <= kBears && !always) return false;
    bears_ = 0;  // also when he says nothing now: what was during the rest does not come back later
    if (now < quiet_until_ && !always) return false;
    const float dice = float(mix64(std::bit_cast<u64>(now)) >> 40) * 0x1p-24f;
    quiet_until_ = now + double(kShortest + (kLongest - kShortest) * dice);
    return true;
}

}  // namespace coop::sound
