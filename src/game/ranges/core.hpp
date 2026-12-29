// All decisions of this feature in one piece: what the glue tells and asks. The same code for the host and for the
// others; without a session it lets the game do what it always does (docs/SCENES.md, section 8).
#pragma once

#include <memory>
#include <vector>

#include "game/ranges/course.hpp"
#include "game/ranges/port.hpp"
#include "rep/replicator.hpp"

namespace coop::ranges {

/// Since the start of the session, for the log.
struct Counts {
    u32 sent = 0;     // guest: what my player has done to targets
    u32 heard = 0;    // host: what the others have done
    u32 counted = 0;  // of that; the rest came too late
};

class Core {
public:
    explicit Core(Port& port) : port_(port), targets_(port), timed_(port), course_(port), course_along_(port) {}

    // ---- the scene, with and without a session
    /// Everything that it makes by itself is there, and these are its targets.
    void scene_stands(std::vector<Found> targets);
    /// It has gone. Not a word to it from now on.
    void scene_gone();
    /// See ranges.hpp.
    void before_leaving_scene();

    // ---- the session: see mod::Module and rep::Listener
    void session_started(rep::Replicator&);
    /// `goes_on`: only this feature stops, and the others play on.
    void session_ended(bool goes_on = false);
    void world_opened();
    void spawned(const rep::Entity&);
    void state_changed(const rep::Entity&, rep::FieldId);
    void resynced();
    void event(Bytes, rep::PeerId from);

    // ---- frame
    /// `now`: this machine's own clock.
    void update(double now);  // before the game's scripts
    void late(double now);    // after them

    // ---- what the game is about to do, asked from hooks
    /// False: it must not. If the player has asked for it he is told why.
    bool may(Wish);
    /// PracticalShootingChallenge.Setup begins and ends; GiveKit is done, and this is what he has on him now.
    void course_sets_up(bool begins) { kit_.sets_up(begins); }
    void kit_given(std::vector<ThingId> things) {
        kit_.given(std::move(things));
        course_along_.kit_given();
    }
    /// The first DisableChallenge since one was set up is about to begin.
    void course_goes();
    /// ResetPlayerKit. True: the game may do it. False: it was done here, as far as it may be done. `was_set_up`: this course, since it was
    /// cleared away last.
    bool kit_reset(bool was_set_up = false);
    /// What stands here belongs to a course of the host: no score, no end, no start of my player's own.
    bool course_borrowed() const { return course_along_.borrowed(); }
    /// The button at the end of a borrowed course.
    void course_ends_here() { course_along_.ends(); }
    /// The button at the end of my player's own. False: the points are worked out in a moment, and EndChallenge comes again then.
    bool course_may_end() { return !host() || course_.may_end(); }
    /// "Return To Menu" has put my player into the lobby, and has not given him his sight back yet.
    void gone_up() { course_along_.gone_up(); }
    /// The two handlers of Challenge_Manager. True: the game may run its own.
    bool player_died(const Chosen& c) const { return on_death(c) != End::Nothing; }
    bool player_reset(const Chosen& c);

    // ---- what the game does in a timed challenge, from hooks
    /// Host: CompleteChallenge or FailChallenge of the manager.
    void challenge_ended(const Result& result, bool course = false) { course ? course_.ended(result) : timed_.ended(result); }
    /// Guest: my bullet is about to hit target n of the challenge that stands here.
    void challenge_target_struck(int target, Vec3 at);
    /// Guest: where the game wants to put something that the challenge gives out, and where it goes instead.
    Vec3 give_out_at(const Pose& bay, Vec3 stock) const;

    // ---- what is
    Who who() const;
    const Targets& targets() const { return targets_; }
    const Timed& timed() const { return timed_.state(); }     // host
    const Course& course() const { return course_.state(); }  // host
    const CourseGuest& along() const { return course_along_; }
    const Counts& counts() const { return counts_; }
    bool at_rest() const;

private:
    static constexpr double kSayAgain = 2;  // seconds between two refusals in words

    bool host() const { return registry_ && registry_->self() == rep::kHost; }
    bool guest() const { return registry_ && !host(); }
    /// The registry and the scene speak about the same.
    bool in_play() const;
    const rep::Entity* board() const;
    void hear_timed(const rep::Entity&);
    void hear_course(const rep::Entity&);
    void refuse(const char* text);

    void read_board();

    // host
    void catch_up();
    void hear_guests();
    void publish();
    void publish_course(const rep::Entity&);
    void take_back_course(const rep::Entity&);
    bool look_at_the_course();
    // guest
    void along_the_course();
    void send_acts();

    Port& port_;
    Targets targets_;
    TimedHost timed_;
    std::unique_ptr<TimedGuest> along_;
    CourseHost course_;
    CourseGuest course_along_;
    Outbox outbox_;
    Kit kit_;
    Counts counts_;

    rep::Replicator* registry_ = nullptr;
    double now_ = 0;
    bool stands_ = false;
    bool card_ = false;   // has to be put away
    bool dirty_ = false;  // the registry says something about a target that we have not read
    bool led_ = false;    // guest: the host looks after them. Not before his first word, and not while his side is off
    bool course_dirty_ = false;  // guest: the same for the targets of the course
    u32 course_said_ = 0;        // guest: number of the one that the registry speaks of
    u32 course_read_ = 0;        // guest: and of the one whose targets were read
    double refused_at_ = -1e9;
    std::vector<u8> bytes_;

    struct Message {
        rep::PeerId from;
        u32 number;
        std::vector<Act> acts;
    };
    std::vector<Message> messages_;  // host
    u32 answer_ = 0;                 // guest: the newest
};

}  // namespace coop::ranges
