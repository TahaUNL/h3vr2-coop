// The timed challenge for several players. The host starts it and is judged by the game's own code. The others get the
// same targets and the same guns at places of their own, and no clock, score or end of their own: a hit of theirs goes to
// the host and counts there as if he had fired; which targets are down, and how it has ended, comes from him.
#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "game/ranges/outbox.hpp"
#include "game/ranges/stand.hpp"

namespace coop::ranges {

/// Challenge, the runner of the game.
struct Running {
    bool on = false;
    /// Another number: its targets were made anew.
    u64 made = 0;
    float elapsed = 0;  // seconds on its clock
    int targets = 0;
    u64 done = 0;       // as in Timed
};

/// How it has ended, by the game's own count.
struct Result {
    bool completed = false;
    float elapsed = 0;
    i32 points = 0;
    u8 medal = 0;
};

class TimedPort : public virtual RidePort, public virtual WordsPort {
public:
    virtual Running running() = 0;
    /// Id of the challenge that runs.
    virtual std::string challenge() = 0;

    // ---- host
    /// A bullet has hit this target there (from its middle, axes of the world): it counts for the host, with all that
    /// comes of it. The last one ends the challenge from inside this call.
    virtual void strike(int target, Vec3 at) = 0;

    // ---- guest
    /// Makes the targets of this challenge, and what it gives out, without starting it. What was there of another one
    /// goes first. How many targets; -1: this game does not have it. Not inside game::Applying: what is given out are
    /// things of my player.
    virtual int set_up(std::string_view challenge) = 0;
    /// Down for good, or up again. `hit`: just now, with what is seen and heard of it; else it has been so for long.
    virtual void mark(int target, bool down, bool hit) = 0;
    /// Takes all of it away, also what has been given out, unless somebody else has it now. Ends one that runs here.
    virtual void take_down() = 0;
    /// Where the game puts the player of the challenge that was set up. False: that cannot be found.
    virtual bool bay(Pose& out) = 0;
    virtual void show_clock(float elapsed) = 0;

protected:
    ~TimedPort() = default;
};

/// "Gold: 845 points in 23.4 seconds."
std::string words(const Timed&);
/// "Gold", or "Completed" without one.
const char* medal_name(u8 medal);

/// The host watches his own game.
class TimedHost {
public:
    /// Slow motion holds its clock up. The others hear of it when theirs is wrong by so much.
    static constexpr double kClockOff = 0.3;

    explicit TimedHost(TimedPort& port) : port_(port) {}

    /// The registry says nothing yet: another world, or another session.
    void forget();
    /// It says this already.
    void take_over(const Timed& said);
    /// Once per frame. True: state() has something new, until published() is called.
    bool look(double host_time);
    void published() { news_ = false; }
    /// The game shows the result, and has not cleaned up yet.
    void ended(const Result& result);
    /// Somebody else has hit a target. False: it does not count (any more).
    bool act(const Act&);
    const Timed& state() const { return state_; }

private:
    TimedPort& port_;
    Timed state_;
    u64 made_ = 0;
    bool news_ = false, has_result_ = false;
    Result result_;
};

/// A guest shoots along.
class TimedGuest {
public:
    static constexpr double kClockEvery = 0.05;  // seconds

    TimedGuest(TimedPort& port, rep::PeerId self) : port_(port), ride_(port), self_(self) {}

    /// What the host says, in the order in which he has said it. From inside receive(): only kept.
    void told(const Timed& t) { told_.push_back(t); }
    /// My player's bullet is about to hit target n of my challenge.
    void struck(int target, Vec3 at, Outbox&, double now);
    void answered(u32 number);
    /// `silent`: nothing is heard of the host.
    void update(double now, double host_time, bool silent);
    /// This world is over. What stands here of his challenge goes with the next update(), if the scene does not.
    void leave_world();
    /// The session is over: it goes at once.
    void stop();
    void scene_gone();
    /// Something of the host's challenge stands here.
    bool shown() const { return shown_ != 0; }
    bool at_rest() const;

private:
    void begin();
    void end();

    TimedPort& port_;
    Ride ride_;
    rep::PeerId self_;
    std::vector<Timed> told_;
    Timed now_;             // the newest of them
    u32 shown_ = 0;         // number of the one that stands here; 0: none
    bool whole_ = false;    // with the same targets as at the host
    bool bring_ = false;    // my player has to be brought to his place
    bool fresh_ = false;    // just built: what is down in it was hit before he came
    u64 down_ = 0;          // targets that are down here
    std::vector<Asked> asked_;
    double clock_at_ = 0;
};

}  // namespace coop::ranges
