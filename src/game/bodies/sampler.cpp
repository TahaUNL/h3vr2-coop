#include "game/bodies/sampler.hpp"

#include "base/mutation.hpp"

namespace coop::bodies {

namespace {

constexpr float kJump = 0.5f, kJumpSpeed = 15;  // metres in one frame, m/s
constexpr float kLongestFrame = 0.1f;           // after a pause of the machine he is simply somewhere else
constexpr float kGripMoves = 0.0006f, kGripTurns = 0.06f * kDegToRad;
constexpr float kFingersTurn = 0.5f;            // degrees

}  // namespace

float most_turned(const local::Fingers& a, const local::Fingers& b) {
    float least = 1;  // |cos| of half the angle
    for (size_t i = 0; i < a.size(); i++) least = std::min(least, std::fabs(dot(a[i], b[i])));
    return 2 * std::acos(std::min(least, 1.0f)) * kRadToDeg;
}

void Sampler::watch(const local::Player& me, float dt) {
    if (!me.there || !finite(me.eyes.p)) return;
    if (!seen_ || me.rig != rig_) {
        seen_ = true;
        rig_ = me.rig;
        jumped();
    } else if (const float way = distance(me.eyes.p, eyes_); way > kJump && way > kJumpSpeed * clamp(dt, 0.001f, kLongestFrame) && !COOP_MUT("jumps_not_noticed")) {
        jumped();
    }
    eyes_ = me.eyes.p;
}

const Sampler::Sample& Sampler::take(const local::Player& me, const Grip (&grips)[local::kHands], u8 life, double time) {
    if (finite(me.eyes) && finite(me.feet) && std::isfinite(me.yaw) && std::isfinite(me.room_floor)) {
        sample_.body.eyes = me.eyes;
        sample_.body.feet = me.feet.y;
        sample_.body.room_floor = me.room_floor;
        sample_.body.yaw = me.yaw;
    }
    sample_.body.cut = cut_ % kCuts;
    sample_.body.life = life % kCuts;

    for (int h = 0; h < local::kHands; h++) {
        const local::HandState& hand = me.hand[h];
        HandSample& s = sample_.hand[h];
        const bool holds = grips[h].item != rep::kNoEntity && finite(grips[h].wrist);
        if (holds) {
            // On the same thing it moves only when he takes another grip. Tiny differences are not worth sending.
            const bool same = s.on == grips[h].item && distance(s.wrist.p, grips[h].wrist.p) < kGripMoves &&
                              angle_between(s.wrist.q, grips[h].wrist.q) < kGripTurns;
            if (!same) s.wrist = grips[h].wrist;
            s.on = grips[h].item;
        } else if (finite(hand.wrist)) {
            s.on = rep::kNoEntity;
            s.wrist = hand.wrist;
        }
        s.cut = sample_.body.cut;

        sample_.fingers_changed[h] = false;
        if (!hand.fingers_known) continue;
        bool sound = true;
        for (const Quat& joint : hand.fingers) sound = sound && finite(joint);
        if (!sound) continue;
        const bool due = time - fingers_at_[h] > kFingerInterval - rep::kNetworkTick / 2 || time < fingers_at_[h];
        const bool still = most_turned(hand.fingers, sample_.fingers[h]) < kFingersTurn && !COOP_MUT("fingers_always");
        if (fingers_known_[h] && (!due || still)) continue;
        sample_.fingers[h] = hand.fingers;
        sample_.fingers_changed[h] = fingers_known_[h] = true;
        fingers_at_[h] = time;
    }
    return sample_;
}

}  // namespace coop::bodies
