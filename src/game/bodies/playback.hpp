// The streams of one other player, put together to one picture of him: body, hands and fingers of the same
// moment, his hands on what he holds.
#pragma once

#include "game/bodies/fields.hpp"
#include "rep/interp.hpp"

namespace coop::bodies {

/// Where the things of the world are shown in this frame.
class Things {
public:
    /// World pose of an item that belongs to `owner`, as it is drawn here. False: it is not drawn, or this machine
    /// does not know yet that it is his; then it is still somewhere else.
    virtual bool shown_at(rep::EntityId item, rep::PeerId owner, Pose& out) = 0;

protected:
    ~Things() = default;
};

/// He, in this frame.
struct Picture {
    Pose eyes;
    Vec3 feet;
    float room_floor = 0;
    float yaw = 0;
    Vec3 velocity;     // of his feet, evened out
    Pose wrist[local::kHands];
    local::Fingers fingers[local::kHands]{};
    /// He was somewhere else in the last frame and did not move here.
    bool jumped = false;
};

/// What rep::Track promises holds for him as a whole: he goes his way, also over a network that stops for a moment now and
/// then, and what he holds stays in his hand. Here is what it cannot know: which life is shown, when he is somewhere else,
/// and where a hand belongs of which nothing is known.
class Playback {
public:
    Playback();
    void body(double time, const BodySample&);
    void hand(int hand, double time, const HandSample&);
    void fingers(int hand, double time, const local::Fingers& f) { hands_[hand].fingers.push(time, f, 0, kFingerInterval); }
    /// The streams begin anew.
    void clear() { *this = {}; }

    /// The two newest samples of his body, and the seconds between them. This is how he moves as he says, not as he is seen
    /// here. 0: they do not belong together, or are too far apart to say anything.
    float last_step(BodySample& from, BodySample& to) const;

    /// Once per frame. `life`: LifeState::number of his present life. False: nothing of this life is there yet,
    /// `out` is as before.
    bool show(const rep::Playback& now, u8 life, rep::PeerId who, Things&, float dt, Picture& out);

private:
    struct Hand {
        rep::Track<HandSample> samples;
        double told_at = 0;                 // time of the newest
        u32 far_away = 0;                   // as for the body
        rep::Track<local::Fingers> fingers;
        /// The wrist in the last frame, relative to his eyes and the direction of his body.
        Pose beside;
        rep::EntityId on = rep::kNoEntity;  // what it was drawn on
        bool guessed = true;                // nobody could say where it is: it went along with the body
        // It was drawn in the wrong place, and comes to the right one.
        Pose off;
        float off_share = 0;
    };
    void show_hand(int hand, const rep::Playback& now, u8 cut, rep::PeerId who, Things&, float dt, Picture& out);

    rep::Track<BodySample> body_;
    BodySample told_[2];      // the last two
    double told_at_ = 0;      // time of the newest
    float step_ = 0;          // seconds between them; 0: they do not belong together
    u32 far_away_ = 0;        // how often he was somewhere else after a silence
    Hand hands_[local::kHands];

    bool shown_ = false;
    double shown_at_ = 0;     // Playback::time of the last frame
    u32 cut_ = 0;
    BodySample last_;         // as it was shown
};

}  // namespace coop::bodies
