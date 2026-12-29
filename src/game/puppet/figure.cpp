#include "game/puppet/figure.hpp"

#include "base/mutation.hpp"

namespace coop::puppet {

namespace {

constexpr Vec3 kUp{0, 1, 0};
constexpr float kLowerEnd = kLowestLink - kHalfLink;  // of the lowest link, above the ground
constexpr float kMostStretch = 0.1f;                   // of one joint
// Under his eyes. Metres that the legs go forward for each metre down, and the way of the waist that gives them all of that: he sees them from
// then on.
constexpr float kLegsForward = 0.2f, kLegsFollow = 0.15f;
// The chest ends that far below his eyes, or the waist is held back, by so much for each metre that is missing.
constexpr float kChestBelowEyes = 0.05f, kHeldBack = 0.6f;

struct Key {
    float height, degrees, slope;
};

// PlayerMirrorBody.crouchCurves of the figure behind the mirror in the hub.
constexpr Key kFold0[] = {{0.0f, 90.0f, 0.0f},        {0.3f, 90.0f, 0.0f},       {0.78f, 88.0f, -14.36576f},
                          {1.0f, 80.46729f, -52.59243f}, {1.15f, 72.0f, -73.06257f}, {1.35f, 45.0f, -198.2707f},
                          {1.501343f, 0.0f, 0.0f}};
constexpr Key kFold1[] = {{0.0f, 88.0f, 0.0f},        {0.45f, 88.0f, 0.699315f}, {0.6f, 84.07679f, -41.31817f},
                          {0.78f, 75.0f, -81.98348f}, {1.01f, 49.0f, -122.8916f}, {1.16f, 30.0f, -125.7173f},
                          {1.35f, 9.84f, -117.2048f}, {1.5f, 0.0f, 0.0f}};
constexpr Key kFold2[] = {{0.0f, 80.0f, 0.0f},        {0.33f, 80.0f, 0.0f},      {0.45f, 72.0f, -119.4421f},
                          {0.6f, 49.0f, -152.3587f},  {0.78f, 27.0f, -69.16138f}, {1.01f, 16.0f, -52.45045f},
                          {1.16f, 8.2f, -48.13987f},  {1.5f, 0.0f, 0.0f}};

/// Unity's AnimationCurve for keys without weights.
float evaluate(std::span<const Key> keys, float x) {
    if (!(x > keys.front().height)) return keys.front().degrees;
    if (x >= keys.back().height) return keys.back().degrees;
    size_t i = 0;
    while (x > keys[i + 1].height) i++;
    const Key &a = keys[i], &b = keys[i + 1];
    const float length = b.height - a.height, u = (x - a.height) / length, v = 1 - u;
    return a.degrees * (1 + 2 * u) * v * v + a.slope * length * u * v * v + b.degrees * u * u * (3 - 2 * u) - b.slope * length * u * u * v;
}

Quat turned(float yaw) { return axis_angle(kUp, yaw); }
Quat bent_forward(float degrees) { return axis_angle({1, 0, 0}, degrees * kDegToRad); }

/// So high the middle of the head is when the figure of the prefab is bent like somebody with these legs whose head is at `height`. Bent like
/// him, he is higher or lower than it by what is upright of his open joints.
float as_the_figure(float height, const Joints& open) {
    float same = height;
    if (COOP_MUT("small_ones_stand_bent")) return same;
    for (float gap : open) same -= gap;  // he stands
    for (int round = 0; round < 20; round++) {
        float next = height;
        for (int i = kLowerLegs; i <= kTorso; i++) next -= open[size_t(i)] * std::cos(fold(i, same) * kDegToRad);
        if (std::fabs(next - same) < 1e-5f) return next;
        same = next;
    }
    return same;
}

/// Hangs the three lower links under a head that is already there.
void hang(Links& links, float ground, float yaw, float tall) {
    const Joints open = open_joints(tall);
    const Vec3 neck = lower_joint(links[kHead]);
    const float height = as_the_figure(neck.y - ground + kHalfLink, open);
    const Quat facing = turned(yaw);
    for (int i = kLowerLegs; i <= kTorso; i++) links[size_t(i)].q = normalized(facing * bent_forward(fold(i, height)));
    links[kTorso].q = slerp(links[kTorso].q, links[kHead].q, 0.25f);

    float reach = kLowerEnd;
    for (int i = kLowerLegs; i <= kTorso; i++) reach += (links[size_t(i)].q * kUp).y * (2 * kHalfLink + open[size_t(i)]);
    const float missing = neck.y - ground - reach;
    const float gap = clamp(missing / 3, 0.0f, kMostStretch);
    // The other way round it is mostly a centimetre or two, and the neck takes it. Lower than the figure can fold,
    // the body lies on the ground behind the head and does not sink into it.
    const float lift = COOP_MUT("body_sinks") ? 0.0f : std::max(-missing, 0.0f);

    Vec3 joint = neck + kUp * lift;
    for (int i = kTorso; i >= kLowerLegs; i--) {
        Pose& link = links[size_t(i)];
        joint.y -= gap;
        link.p = joint - link.q * (kUp * (kHalfLink + open[size_t(i)]));
        joint = lower_joint(link);
    }
}

/// The rotation that takes the unit vector `a` to `b`, the shortest way.
Quat between(Vec3 a, Vec3 b) {
    const float d = dot(a, b);
    if (d < -0.9999f) return axis_angle(normalized(cross(std::fabs(a.x) < 0.9f ? Vec3{1, 0, 0} : Vec3{0, 0, 1}, a)), kPi);
    const Vec3 axis = cross(a, b);
    return normalized(Quat{axis.x, axis.y, axis.z, 1 + d});
}

/// `direction`, but not further than `most` radians away from `from` (both unit vectors).
Vec3 within(Vec3 from, Vec3 direction, float most) {
    const float angle = std::acos(clamp(dot(from, direction), -1.0f, 1.0f));
    if (angle <= most || COOP_MUT("swings_round_and_round")) return direction;
    const Quat way = between(from, direction);
    return slerp(Quat{}, way, most / angle) * from;
}

struct Spring {
    float frequency, damping;  // rad/s, share of the critical damping
    float most;                // radians
};
// By the look of the game's own figures, which lean 6 degrees per m/s² and at most 20 degrees.
constexpr Spring kUpperSpring{10.0f, 0.45f, 0.38f}, kLowerSpring{8.0f, 0.35f, 0.55f};
constexpr float kWaddle = 0.05f;                       // metres to each side at the lower end
constexpr float kStandsBelow = 0.25f, kWalksAt = 0.9f;  // m/s

}  // namespace

Links standing_links() {
    Links links;
    for (int i = 0; i < kLinks; i++) links[size_t(i)].p = {0, kLowestLink + 2 * kHalfLink * float(i), 0};
    return links;
}

float fold(int link, float height) {
    switch (link) {
        case kLowerLegs: return evaluate(kFold0, height);
        case kUpperLegs: return evaluate(kFold1, height);
        case kTorso: return evaluate(kFold2, height);
        default: return 0;
    }
}

float how_tall(bool sits, float calibrated, float nodded) {
    const float eyes = sits || !(calibrated >= 0.5f && calibrated <= 2.5f) ? kStandingEyes : calibrated;
    return std::round(clamp(eyes + nodded, kShortest, kTallest) * 100) / 100;
}

Joints open_joints(float tall) {
    const float more = tall - kStandingEyes, legs = std::min(more / 2, kMostStretch);
    return {legs, legs, more - 2 * legs};
}

Joints joints_of_a_corpse(float tall) {
    Joints open = open_joints(tall);
    if (!COOP_MUT("a_corpse_bursts_by_itself"))
        for (float& gap : open) gap = std::max(gap, kLinkCore + kLinkRadius - 2 * kHalfLink);
    return open;
}

Links body_links(const Stance& stance) {
    Links links;
    links[kHead].q = normalized(stance.eyes.q);
    links[kHead].p = stance.eyes.p - (COOP_MUT("head_beside_the_eyes") ? Vec3{0, kEyes.y, 0} : links[kHead].q * kEyes);
    const float eyes = stance.eyes.p.y + (COOP_MUT("longer_when_he_looks_at_himself") ? 0.0f : nodded(links[kHead].q));
    const float lifted = COOP_MUT("gets_longer") ? 0.0f : std::max(eyes - stance.feet - stance.tall, 0.0f);
    hang(links, stance.feet + lifted, stance.yaw, stance.tall);
    return links;
}

float Growing::follow(float tall, float dt, bool at_once) {
    constexpr float kPerSecond = 0.5f;
    const float most = kPerSecond * std::max(dt, 0.0f), way = tall - now_;
    if (at_once || now_ == 0 || std::fabs(way) <= most || COOP_MUT("grows_with_a_jerk")) now_ = tall;
    else now_ += way > 0 ? most : -most;
    return now_;
}

Links under_his_eyes(const Links& links, const Stance& stance) {
    Links mine = links;
    const float lifted = COOP_MUT("inside_my_own_shirt") ? 0.0f : std::max(upper_joint(links[kTorso]).y - lower_joint(links[kHead]).y, 0.0f);
    for (int i = kLowerLegs; i <= kTorso; i++) mine[size_t(i)].p.y -= lifted;

    const Vec3 eyes = stance.eyes.p, waist = lower_joint(mine[kTorso]), off{waist.x - eyes.x, 0, waist.z - eyes.z};
    const float missing = COOP_MUT("my_chest_is_in_my_face") ? 0.0f : std::max(upper_joint(mine[kTorso]).y - (eyes.y - kChestBelowEyes), 0.0f);
    const float held = COOP_MUT("my_chest_jumps_back") ? (missing > 0 ? 0.06f : 0.0f) : kHeldBack * missing;
    const float most = (COOP_MUT("my_belly_is_in_my_face") ? 0.05f : kWaistBehindEyes) + held;
    const float behind = length(off), nearer = behind - most;
    if (!(nearer > 0) || COOP_MUT("my_body_stands_behind_me")) return mine;

    // The waist comes from wherever it is: then it stands still while he looks round himself. The legs go where his torso faces.
    const Vec3 to_his_eyes = off / -behind, forward = COOP_MUT("my_feet_follow_my_eyes") ? to_his_eyes : turned(stance.yaw) * Vec3{0, 0, 1};
    const float follow = COOP_MUT("my_legs_jump_forward") ? 1.0f : clamp01(nearer / kLegsFollow);
    const float legs = COOP_MUT("my_belly_hides_my_legs") ? 0.0f : kLegsForward * follow * follow * (3 - 2 * follow);
    Vec3 moved;
    for (int i = kTorso; i >= kLowerLegs; i--) {
        Pose& link = mine[size_t(i)];
        const Vec3 top = upper_joint(link), bottom = lower_joint(link);
        Vec3 way = bottom - top;
        if (i == kTorso) {
            way = (way + to_his_eyes * nearer) / (2 * kHalfLink);
            way.y = 0;
            way.y = -std::sqrt(std::max(1 - length_sq(way), 0.0f));
        } else {
            way += forward * (legs * std::max(-way.y, 0.0f));
        }
        way = normalized(way);
        link.q = normalized(between(link.q * -kUp, way) * link.q);
        link.p = top + moved + way * kHalfLink;
        moved = lower_joint(link) - bottom;
    }
    return mine;
}

Links joined(const Links& links, float tall) {
    Links closed = links;
    if (COOP_MUT("falls_stretched")) return closed;
    const Joints open = joints_of_a_corpse(tall);
    // The end of the link above it belongs to this place of a link.
    const auto joint = [&](int i) { return closed[size_t(i)].point({0, kHalfLink + open[size_t(i)], 0}); };
    for (int i = kTorso + 1; i < kLinks; i++) closed[size_t(i)].p += joint(i - 1) - lower_joint(closed[size_t(i)]);
    for (int i = kTorso - 1; i >= 0; i--) closed[size_t(i)].p += lower_joint(closed[size_t(i + 1)]) - joint(i);
    if (open == open_joints(tall)) return closed;
    // His corpse is a little longer than he was. Whatever begins in the ground is thrown out of it, or falls through it.
    const auto lowest = [](const Links& of) {
        float y = lower_joint(of[0]).y;
        for (const Pose& link : of) y = std::min({y, lower_joint(link).y, upper_joint(link).y});
        return y;
    };
    const float deeper = std::max(lowest(links) - lowest(closed), 0.0f);
    for (Pose& link : closed) link.p.y += deeper;
    return closed;
}

namespace {

// What the game's own enemies do on their way out of a tube, by the share of them that has come. What is in the opening shakes, and the legs are
// kicked aside by what comes after them.
struct Kick {
    float begins, ends, most;  // radians
};
constexpr Kick kKicks[kLinks] = {{0.33f, 0.8f, 0.9f}, {0.55f, 0.88f, 0.3f}, {}, {}};
constexpr float kShakes = 0.12f, kShakesPerBirth = 5;
constexpr float kHangsDown = 6 * kHalfLink + 2 * kInTheOpening;  // the way that each link goes, of who is as tall as the figure
constexpr float kHandsBeside = 0.22f;                              // from the middle of the body, while it hangs limp

/// He hangs limp and straight until his head comes. With it he comes to himself: 1: he has the pose that he really has.
float awake(float way) {
    const float t = clamp01(1 - way / (0.3f * kHangsDown));
    return t * t * (3 - 2 * t);
}
/// 1 as long as something is not through the opening, 0 when it has come. `below`: metres.
float held(float below) { return clamp01(1 - below / kInTheOpening); }
/// So far he still has to go.
float way_left(float out, float tall) { return (kHangsDown + (tall - kStandingEyes)) * (1 - out); }

}  // namespace

Links let_out(const Links& hangs, const Pose& exit, float out, float tall, u64 seed) {
    out = clamp01(out);
    if (out >= 1) return hangs;
    const Quat upright = yaw_towards(exit.q * Vec3{0, 0, 1});
    const float side = float(seed % 628) * 0.01f, turn = out * kShakesPerBirth * 2 * kPi, way = way_left(out, tall);
    const Vec3 kicks_about = axis_angle(kUp, side) * Vec3{1, 0, 0};

    Links links;
    Vec3 moved;  // the joint above, by what the links above do
    const Joints open = open_joints(tall);
    float opened = 0;  // the joints down to this link
    for (int i = kHead; i >= kLowerLegs; i--) {
        if (i < kHead) opened += open[size_t(i)];
        const float below = kInTheOpening + 2 * kHalfLink * float(kHead - i) + opened - way, grip = held(below);
        const float shakes = kShakes * grip;
        Pose link{exit.p - kUp * (COOP_MUT("sticks_out_of_the_top") ? below : std::max(below, -kInTheOpening)),
                  upright * axis_angle({1, 0, 0}, shakes * std::sin(turn + side)) * axis_angle({0, 0, 1}, shakes * std::sin(1.3f * turn))};
        const Vec3 joint = upper_joint(link), end = lower_joint(link);
        if (const Kick& kick = kKicks[i]; kick.most > 0 && !COOP_MUT("comes_like_a_stick")) {
            const float wave = std::sin(kPi * clamp01((out - kick.begins) / (kick.ends - kick.begins)));
            link.q = normalized(axis_angle(kicks_about, kick.most * wave * wave * (1 - grip)) * link.q);
            link.p = joint - link.q * (kUp * kHalfLink);
        }
        link.p += moved;
        moved = lower_joint(link) - end;
        const Pose& his = hangs[size_t(i)];
        links[size_t(i)] = lerp(link, {his.p + kUp * way, his.q}, awake(way));
    }
    return links;
}

Pose let_out(const Pose& wrist, const Pose& hangs, const Pose& exit, float out, float tall) {
    out = clamp01(out);
    if (out >= 1) return wrist;
    const Vec3 arm = COOP_MUT("his_hands_come_first") ? wrist.p : hangs.p;
    const float way = way_left(out, tall), below = std::max(exit.p.y - arm.y - way, -kInTheOpening);
    const Vec3 beside{arm.x - exit.p.x, 0, arm.z - exit.p.z};
    const Vec3 limp = exit.p - kUp * below + normalized(beside, {}) * (std::min(length(beside), kHandsBeside) * (1 - held(below)));
    return {lerp(limp, wrist.p + kUp * way, awake(way)), wrist.q};
}

float distance_to_link(const Pose& link, Vec3 point) {
    const Vec3 local = inverse(link.q) * (point - link.p);
    return length(local - Vec3{0, clamp(local.y, -kLinkCore, kLinkCore), 0}) - kLinkRadius;
}

Nearest nearest_link(const Links& links, Vec3 point) {
    Nearest best{kLowerLegs, distance_to_link(links[kLowerLegs], point)};
    for (int i = kUpperLegs; i < kLinks; i++)
        if (const float d = distance_to_link(links[size_t(i)], point); d < best.distance) best = {i, d};
    return best;
}

Vec3 nearest_skin(const Links& links, Vec3 point) {
    const Pose& link = links[size_t(nearest_link(links, point).link)];
    const Vec3 local = inverse(link.q) * (point - link.p);
    const Vec3 core{0, clamp(local.y, -kLinkCore, kLinkCore), 0};
    return link.point(core + normalized(local - core) * kLinkRadius);
}

void Swing::apply(Links& links, float dt, bool jump) {
    Pose &upper = links[kUpperLegs], &lower = links[kLowerLegs];
    const Vec3 hip = upper_joint(upper), knee = lower_joint(upper), foot = lower_joint(lower);
    const Vec3 gap = upper_joint(lower) - knee;
    if (!started_ || jump) {
        *this = {};
        started_ = true;
        upper_ = {knee, {}, knee};
        lower_ = {foot, {}, foot};
        hip_ = hip;
        return;
    }
    dt = std::max(dt, 0.0f);

    // Walking: to one side, to the other, in the rhythm of the game's figures.
    Vec3 side;
    if (dt > 0) {
        Vec3 way = (hip - hip_) / dt;
        way.y = 0;
        hip_ = hip;
        const float speed = std::min(length(way), 8.0f);
        const float walks = clamp01((speed - kStandsBelow) / (kWalksAt - kStandsBelow));
        walk_ += (walks - walk_) * clamp01(dt * 6);
        const float pace = clamp(std::pow(speed, 0.33f) - 0.05f, 0.0f, 2.0f);
        stride_ += pace * dt * 1.25f * walk_;
        stride_ -= std::floor(stride_);
        side = upper.q * Vec3{1, 0, 0};
        side.y = 0;
        side *= std::sin(stride_ * 2 * kPi) * kWaddle * walk_ * std::min(pace / 2, 1.0f);
    }

    const auto follow = [dt](End& end, Vec3 wanted, const Spring& spring) {
        if (!(dt > 0)) return;
        const Vec3 before = end.wanted, velocity = (wanted - before) / dt;
        const int steps = std::max(int(std::ceil(dt * 120)), 1);
        const float step = dt / float(steps);
        for (int i = 1; i <= steps; i++) {
            const Vec3 off = lerp(before, wanted, float(i) / float(steps)) - end.at;
            end.velocity += (off * (spring.frequency * spring.frequency) +
                             (velocity - end.velocity) * (2 * spring.damping * spring.frequency)) * step;
            end.at += end.velocity * step;
        }
        end.wanted = wanted;
    };
    const auto hang_from = [](Pose& link, Vec3 joint, End& end, float most) {
        const Vec3 down = link.q * -kUp;
        const Vec3 swung = within(down, normalized(end.at - joint, down), most);
        link.q = normalized(between(down, swung) * link.q);
        link.p = joint + swung * kHalfLink;
        end.at = joint + swung * (2 * kHalfLink);
    };
    follow(upper_, knee + side * 0.5f, kUpperSpring);
    hang_from(upper, hip, upper_, kUpperSpring.most);
    follow(lower_, foot + side, kLowerSpring);
    hang_from(lower, lower_joint(upper) + gap, lower_, kLowerSpring.most);
}

Vec3 mirrored(const Pose& mirror, Vec3 point) {
    Vec3 local = inverse(mirror.q) * (point - mirror.p);
    local.z = -local.z;
    return mirror.point(local);
}

Pose mirrored(const Pose& mirror, const Pose& pose) {
    // Forward and up are reflected; right turns round, or it would not be a rotation. That is what the game does
    // with LookRotation, written out.
    const Quat q = inverse(mirror.q) * pose.q;
    if (COOP_MUT("image_looks_away")) return {mirrored(mirror, pose.p), pose.q};
    return {mirrored(mirror, pose.p), normalized(mirror.q * Quat{-q.z, q.w, -q.x, q.y})};
}

}  // namespace coop::puppet
