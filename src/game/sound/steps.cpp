#include <algorithm>
#include <cmath>

#include "base/mutation.hpp"
#include "game/puppet/figure.hpp"
#include "game/sound/sound.hpp"

namespace coop::sound {

namespace {

// Of SosigBody.TickFootsteps; bobSpeedMult is the same for all bodies of the game.
constexpr float kBobSpeed = 2.5f, kSlowestPace = 0.05f;

// What is shown does not move as evenly as the game's own walker, and trembles a little when he stands.
constexpr float kEvenOut = 0.1f;      // seconds
constexpr float kStands = 0.15f;      // m/s
constexpr float kLongestStride = 1;   // metres in one frame; more: he was put there

// Of players. The game's step is 12 semitones lower or higher for its parameter "Pitch" of -12 or 12, one up or down by chance, and 16 dB
// quieter without "Intensity".
constexpr float kLower = 3, kCalmer = 0.8f;
constexpr float kLeans = 0.25f;     // metres that his neck can be beside his feet
constexpr float kFirst = 0.22f;     // metres further than that nobody leans: he has set out
constexpr float kBends = 0.5f;      // so much further for each metre that his neck has gone down or up: he picks something up
constexpr float kShortest = 0.3f;   // metres: the law makes the steps of who creeps shorter than anybody's
constexpr float kShuffles = 0.4f;   // seconds: who stands puts them under himself again, and nobody hears it
constexpr float kFastest = 6;       // m/s. He runs at 4.5; who catches up after a pause of the network flies
constexpr float kRests = 0.3f;      // seconds after which he begins anew

float pace_at(float speed) { return speed < kStands && !COOP_MUT("standing_ones_step") ? 0 : clamp(std::pow(speed, 0.33f) - 0.05f, 0, 2); }
void sounds_like(float pace, float& intensity, float& pitch) {
    intensity = clamp01(pace * 0.5f);
    pitch = intensity * 4 - 2;
}

Vec3 across(Vec3 way) { return {way.x, 0, way.z}; }

}  // namespace

bool Steps::next(Vec3 legs, float dt, float& intensity, float& pitch) {
    const Vec3 way = legs - legs_;
    const float went = std::sqrt(way.x * way.x + way.z * way.z);
    if (!walking_ || !(dt > 0) || !(went < kLongestStride)) {
        *this = {};
        walking_ = true;
        legs_ = legs;
        return false;
    }
    legs_ = legs;
    speed_ += (went / dt - speed_) * std::min(dt / kEvenOut, 1.0f);

    const float pace = pace_at(speed_);
    if (pace >= kSlowestPace) {
        samples_++;
        average_ += (pace - average_) / float(samples_);
    }
    way_ += pace * dt * kBobSpeed;
    if (way_ < 1) return false;

    sounds_like(average_, intensity, pitch);
    way_ = clamp01(way_ - 1);
    average_ = 0;
    samples_ = 0;
    return true;
}

bool PlayerSteps::next(const Pose& eyes, float dt, float& intensity, float& pitch) {
    const Vec3 neck = COOP_MUT("his_head_walks") ? eyes.p : eyes.point(-puppet::kEyesFromNeck);
    const float went_on = length(across(neck - neck_));
    if (!known_ || !(dt > 0) || !finite(neck) || !(went_on < kLongestStride)) {
        *this = {};
        known_ = finite(neck);
        neck_ = feet_ = neck;
        return false;
    }
    speed_ += (went_on / dt - speed_) * std::min(dt / kEvenOut, 1.0f);
    neck_ = neck;
    if (speed_ < kStands && !COOP_MUT("his_feet_stay_behind")) feet_ = lerp(feet_, neck, std::min(dt / kShuffles, 1.0f));

    const Vec3 way = across(neck - feet_);
    const float apart = length(way), left_behind = apart - (COOP_MUT("his_head_walks") ? 0.0f : kLeans);
    float went = 0;
    if (left_behind > 0) {
        feet_ += way * (left_behind / apart);
        went = COOP_MUT("a_drum_roll_after_a_pause") ? left_behind : std::min(left_behind, kFastest * dt);
    }
    gone_.x += went;
    way_ += went;
    rests_ = went > 0 ? 0 : rests_ + dt;
    if (rests_ > kRests) law_.stop(), gone_ = {}, way_ = 0, due_ = false, sets_out_ = true;
    if (!(went > 0)) return false;  // he has stopped, or the network has for a moment: his next step waits for him
    if (sets_out_ && !COOP_MUT("one_step_is_no_step")) {
        const float bends = COOP_MUT("bends_down_with_a_step") ? 0.0f : kBends * std::fabs(neck.y - feet_.y);
        if (way_ < kFirst + bends) return false;
        sounds_like(pace_at(clamp(speed_, kStands, kFastest)), intensity_, pitch_);
    } else {
        due_ |= law_.next(gone_, dt, intensity_, pitch_);
        if (!due_ || way_ < kShortest) return false;
    }
    sets_out_ = due_ = false;
    way_ = 0;
    const bool alike = COOP_MUT("friends_sound_like_enemies");
    intensity = intensity_ * (alike ? 1 : kCalmer);
    pitch = pitch_ - (alike ? 0 : kLower);
    return true;
}

}  // namespace coop::sound
