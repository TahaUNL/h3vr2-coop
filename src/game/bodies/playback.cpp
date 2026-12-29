#include "game/bodies/playback.hpp"

#include "base/mutation.hpp"

namespace coop::bodies {

namespace {

constexpr float kReach = 1.5f;       // from the eyes to a wrist: further away it is not his hand
constexpr float kSettles = 0.04f;    // seconds: time constant with which a hand comes to what it takes
constexpr float kFurthest = 0.5f, kWidest = 60 * kDegToRad;  // if it is further away than that it jumps there
constexpr float kEvenVelocity = 0.1f;

// Seconds, metres. After a longer silence rep::Track brings him straight to where he is now. Who is that far away jumps.
constexpr double kSilence = 0.3;
constexpr float kTooFar = 1.5f;
constexpr double kForgotten = 0.3;   // seconds without a frame: nobody remembers where he was seen last
constexpr float kLongestStep = 0.5f;  // seconds between two samples that say how he moves

/// Where a hand hangs of which nothing is known.
constexpr Vec3 kHanging[local::kHands] = {{-0.25f, -0.75f, 0.05f}, {0.25f, -0.75f, 0.05f}};

u32 cut_of(const BodySample& s) { return u32(s.cut) | u32(s.life) << 3; }

bool somewhere_else(double silence, Vec3 before, Vec3 now) {
    return silence > kSilence && distance(before, now) > kTooFar && !COOP_MUT("flies_home_after_a_silence");
}

}  // namespace

Playback::Playback() {
    for (int h = 0; h < local::kHands; h++) hands_[h].beside.p = kHanging[h];
}

void Playback::body(double time, const BodySample& s) {
    const bool same_movement = !body_.empty() && cut_of(told_[1]) == cut_of(s);
    step_ = same_movement ? float(time - told_at_) : 0.0f;
    if (somewhere_else(step_, told_[1].eyes.p, s.eyes.p)) far_away_++;
    told_[0] = told_[1];
    told_[1] = s;
    told_at_ = time;
    body_.push(time, s, cut_of(s) | far_away_ << 6);
}

void Playback::hand(int h, double time, const HandSample& s) {
    Hand& hand = hands_[h];
    if (!hand.samples.empty() && hand.samples.newest().on == s.on && somewhere_else(time - hand.told_at, hand.samples.newest().wrist.p, s.wrist.p)) hand.far_away++;
    hand.told_at = time;
    hand.samples.push(time, s, s.cut | hand.far_away << 3);
}

float Playback::last_step(BodySample& from, BodySample& to) const {
    from = told_[0];
    to = told_[1];
    return step_ > 0 && step_ < kLongestStep ? step_ : 0;
}

bool Playback::show(const rep::Playback& now, u8 life, rep::PeerId who, Things& things, float dt, Picture& out) {
    if (body_.empty()) return false;
    const BodySample body = body_.at(now);
    if (body.life != life % kCuts && !COOP_MUT("shows_the_last_life")) {
        shown_ = false;
        return false;
    }
    dt = std::max(dt, 0.0f);
    if (now.time > shown_at_ + kForgotten && !COOP_MUT("comes_from_where_he_was")) shown_ = false;
    shown_at_ = now.time;
    // Nobody goes that far in one frame: body() has said that he jumps there.
    const bool far = distance(last_.eyes.p, body.eyes.p) > kTooFar;
    out.jumped = !shown_ || far || cut_of(body) != cut_;

    const Vec3 feet{body.eyes.p.x, body.feet, body.eyes.p.z};
    if (out.jumped) out.velocity = {};
    else if (dt > 0) out.velocity = lerp(out.velocity, (feet - Vec3{last_.eyes.p.x, last_.feet, last_.eyes.p.z}) / dt, clamp01(dt / kEvenVelocity));
    out.eyes = body.eyes;
    out.feet = feet;
    out.room_floor = body.room_floor;
    out.yaw = body.yaw;
    shown_ = true;
    cut_ = cut_of(body);
    last_ = body;
    for (int h = 0; h < local::kHands; h++) show_hand(h, now, body.cut, who, things, dt, out);
    return true;
}

void Playback::show_hand(int h, const rep::Playback& now, u8 cut, rep::PeerId who, Things& things, float dt, Picture& out) {
    Hand& hand = hands_[h];
    if (!hand.fingers.empty()) out.fingers[h] = hand.fingers.at(now);

    const auto place = [&](rep::EntityId on, const Pose& wrist, Pose& world) {
        world = wrist;
        if (on != rep::kNoEntity) {
            Pose thing;
            if (!things.shown_at(on, who, thing)) return false;
            world = thing * wrist;
        }
        return distance(world.p, out.eyes.p) < kReach || COOP_MUT("hands_fly_away");
    };

    const Pose frame{out.eyes.p, axis_angle({0, 1, 0}, out.yaw)};
    const Pose before = frame * hand.beside;
    Pose wrist = before;
    rep::EntityId on = rep::kNoEntity;
    bool known = false, follows = false;  // follows: it goes on from where it was drawn in the last frame
    if (!hand.samples.empty()) {
        const HandSample s = hand.samples.at(now);
        Pose to, from;
        if (s.cut == cut) {
            const bool knows_to = place(s.on, s.wrist, to), knows_from = s.share < 1 && place(s.from_on, s.from_wrist, from);
            known = knows_to || knows_from;
            on = knows_to ? s.on : s.from_on;
            follows = !hand.guessed && ((knows_to && hand.on == s.on) || (knows_from && hand.on == s.from_on));
            if (known) wrist = knows_to && knows_from ? lerp(from, to, s.share) : knows_to ? to : from;
        }
    }

    if (out.jumped) {
        hand.off_share = 0;
    } else if (known && !follows) {
        const bool near = distance(before.p, wrist.p) < kFurthest && angle_between(before.q, wrist.q) < kWidest;
        hand.off = relative(wrist, before);
        hand.off_share = near ? 1.0f : 0.0f;
    }
    if (known && hand.off_share > 0.01f) {
        hand.off_share *= std::exp(-dt / kSettles);
        wrist = wrist * lerp(Pose{}, hand.off, hand.off_share);
    }
    hand.on = on;
    hand.guessed = !known;
    out.wrist[h] = wrist;
    hand.beside = relative(frame, wrist);
}

}  // namespace coop::bodies
