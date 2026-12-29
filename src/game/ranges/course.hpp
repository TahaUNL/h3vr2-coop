// A course of the practical shooting range for several players. The host begins it and is judged by the game's own code, which
// works out the points at the end: from its targets, from three counters of shots and from the time of the last one. All of that
// can be added to by others. So they set up the same course with the game's own function, stand in the same start room with
// the same guns and shoot along, and what they do is done in the host's. Nothing is scored, saved or ended at theirs.
#pragma once

#include <array>
#include <functional>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "game/ranges/outbox.hpp"
#include "game/ranges/stand.hpp"
#include "game/ranges/targets.hpp"
#include "game/ranges/timed.hpp"

namespace coop::ranges {

/// PracticalShootingChallenge, the one that stands here, and the judge of the scene.
struct Standing {
    bool there = false;       // its walls and targets are on
    u64 made = 0;             // another number: it was set up anew
    u8 mode = 0;
    int targets = 0, posts = 0;
    bool barrier = false;     // nobody gets out of the start room
    bool running = false;     // by its own word: from the start to the button at the end
    bool judged = false;      // by the word of the judge: not any more when the game has called it off
    float elapsed = 0;        // seconds on the judge's clock
    float last_shot = 0;      // the same, of the last shot
    bool laid_out = false;    // what lay_out() has put there since it was set up is there, whoever has it by now
};

/// Of my player, counted by the game while the course says that it runs.
struct ShotCount {
    int fired = 0, outside = 0;
    int struck = 0;  // his bullets that have met what falls, whether it fell or not. The card of the game takes them for shots that did not miss
};

class CoursePort : public virtual RidePort, public virtual WordsPort {
public:
    // ---- both
    virtual Standing standing() = 0;
    /// Id of the one that stands.
    virtual std::string course() = 0;
    /// Its targets as they were set up, in the order of the game, which is the same everywhere.
    virtual std::vector<Found> course_targets() = 0;
    /// The same, one by one, by their place in that list.
    virtual TargetPort& on_course() = 0;
    /// Where the game puts its player. False: that cannot be found.
    virtual bool start_room(std::string_view course, Pose& out) = 0;
    /// My player has his hand on this post.
    virtual bool hand_on(int post) = 0;
    /// What hangs on this post goes up, or shuts.
    virtual void shutter(int post, bool open) = 0;

    // ---- host
    /// The game leaves the time of the last shot of the attempt before.
    virtual void forget_last_shot() = 0;
    /// Everything that the course lays out once more, for the n-th of the others. It goes with the rest.
    virtual void lay_out(int nth) = 0;
    /// Shots of somebody else. `last_shot`: the new one.
    virtual void count_shots(const ShotCount&, float last_shot) = 0;
    /// The judge's clock goes on from here.
    virtual void put_clock(float elapsed) = 0;
    /// The button at the end.
    virtual void end_course() = 0;

    // ---- guest
    /// What he holds is his, and nobody can get it any more. Asks for it.
    virtual bool hands_are_mine() = 0;
    /// Opens a hand with something that is not his.
    virtual void open_hands_of_others() = 0;
    /// Writes down what he has on him and in his hands. Whether there is a gun among it.
    virtual bool save_me() = 0;
    /// What was written down is on him again. It is forgotten then.
    virtual void give_me_back() = 0;
    virtual void forget_me() = 0;
    /// PracticalShootingChallenge.Setup of this one, without what it lays out: that comes from the host. With `mode` 0 he gets what was
    /// written down. How many targets; -1: this game does not have it, or it could not be done, and nothing of it is left. Not inside
    /// game::Applying: the kit is his.
    virtual int set_up_course(std::string_view course, u8 mode) = 0;
    /// The kit goes, and the course; nothing of it comes any more.
    virtual void put_down_course() = 0;
    /// One that he has begun himself, before he came: it goes, and he has what he had before.
    virtual void call_off_own_course() = 0;
    virtual void open_barrier() = 0;
    /// The game counts his shots, asks for the marked places and warns him, or does not.
    virtual void let_run(bool on) = 0;
    virtual ShotCount shots() = 0;
    /// PracticalShootingChallenge.ScoreEval: the points above every target.
    virtual void judge() = 0;
    /// Where he starts in this scene.
    virtual Pose way_back() = 0;
    /// "Restart Challenge" and "Return To Menu" in the pause menu, which the game has there as long as its player is in a course.
    virtual void pause_menu(bool on) = 0;

protected:
    ~CoursePort() = default;
};

/// "Silver: 118 points in 21.7 seconds, hit factor 5.44."
std::string words(const Course&);

/// The top of a table: a rectangle that lies.
struct TableTop {
    Pose middle;       // its axes x and z go along the sides
    float half_x = 0, half_z = 0;
};
/// The upper side of a box, whichever of its axes points up or down: the tables of a course are boxes that lie on any side. None: it leans.
std::optional<TableTop> top_of_box(const Pose& middle, Vec3 half);
/// A thing on it and the room it takes, seen from above and from its place.
struct Lying {
    Vec3 at;
    float left = -0.07f, right = 0.07f, back = -0.07f, front = 0.07f;  // along x and z of the world
};
/// Where one more of a thing lies that the game puts out at `stock`: turned like that, as near to it on the same table as it goes, with room
/// for a hand around it if there is any, else closer. `free`: nothing of the scene stands there. No place, or no table (null): above it.
Vec3 beside(const Lying& stock, const TableTop*, std::span<const Lying> taken, const std::function<bool(Vec3)>& free = {});

/// Shutters that are open for as long as anybody's hand is on their post. The game opens and shuts them for my own player's hand; but not
/// when somebody else has his on it, nor when that hand was forced open.
class Shutters {
public:
    void shut(CoursePort&, int count);
    /// Nobody has looked for a while: they may stand as they like.
    void doubt() { doubt_ = true; }
    /// After the game's scripts. One bit for each post: `held` has my player's hand on it, whether that counts or not; `wanted`: open.
    void look(CoursePort&, int count, u8 held, u8 wanted);

private:
    u8 open_ = 0, held_ = 0;
    bool doubt_ = false;
};

/// The host watches his own game.
class CourseHost {
public:
    static constexpr float kFar = 60;         // metres; the halls are 70 m apart, the lobby is farther away
    static constexpr double kGone = 5;        // seconds
    static constexpr double kStoodStill = 1;  // the clock has lost so much at once: nobody had this headset on
    /// From the button to the result: the others hear of it, and what they have hit until then comes here.
    static constexpr double kLastWords = 0.25;

    explicit CourseHost(CoursePort& port) : port_(port), targets_(port.on_course()) {}

    /// The registry says nothing about it: another world, or another session.
    void forget();
    /// It says something from before: this feature was switched off. What stands here is told as a new attempt.
    void take_over(u32 number);
    /// Once per frame. `others`: one bit for each player who is in this world; `heard`: of those, who is to be heard of. True: state()
    /// has something new, until published() is called.
    bool look(double host_time, u8 others, u8 heard);
    /// Another attempt since then: with its first word all fields of the old targets go.
    bool fresh() const { return fresh_; }
    bool news() const { return news_; }
    void published() { news_ = fresh_ = false; }
    void scene_gone() {
        targets_.clear();
        ends_at_ = -1;
    }
    /// The button at the end was pressed here, and the game is about to work out the points. False: not yet, look() does it.
    bool may_end();
    /// It does not wait any longer, if it was pressed.
    void end_now();
    /// The game shows the result, and has not cleaned up yet.
    void ended(const Result&);
    /// Somebody else has done this. False: it does not count (any more).
    bool act(const Act&, rep::PeerId from);
    const Course& state() const { return state_; }
    Targets& targets() { return targets_; }
    const Targets& targets() const { return targets_; }

private:
    void begin(const Standing&);
    void end(Course::Phase);
    void watch_the_clock(const Standing&);
    float on_the_clock(double then, const Standing&);

    CoursePort& port_;
    Targets targets_;
    Shutters shutters_;
    Course state_;
    u64 made_ = 0;
    bool news_ = false, fresh_ = false, has_result_ = false;
    Result result_;
    Pose room_;
    bool room_known_ = false;
    double far_since_ = -1;
    std::array<u8, rep::kMaxPeers> hands_{};  // on posts, one bit for each
    u8 laid_out_ = 0;                         // for whom, one bit for each player
    u8 heard_ = 0;                            // who is there and is to be heard of, the same
    double now_ = 0;                          // host time of the last look
    double ends_at_ = -1;                     // the button was pressed
    bool ending_ = false;                     // it ends just now
    struct {
        double at = -1;
        float elapsed = 0;
    } clock_;                                 // when it was seen to move the last time
    struct Still {
        double from = 0, to = std::numeric_limits<double>::lowest();
        float elapsed = 0;
    } stood_still_;                           // when it has done so the last time
};

/// A guest shoots along. Everything that happens to him happens in the dark, and what he had before comes back once, at the end. That
/// goes on when the session is over.
class CourseGuest {
public:
    static constexpr double kAsks = 1;     // seconds for what he holds to become his
    static constexpr double kKit = 1;      // the game gives it five frames after the course was set up
    static constexpr double kAnswers = 1;  // for the last acts, before the result is shown

    explicit CourseGuest(CoursePort& port) : port_(port), targets_(port.on_course()), ride_(port) {}

    void session_starts(rep::PeerId self) { self_ = self; }
    /// What the host says, in the order in which he has said it. From inside receive(): only kept. Course{}: he has none.
    void told(const Course& c) { told_.push_back(c); }
    void answered(u32 number);
    /// What was on its way to the host is lost.
    void lost();
    /// The kit has come.
    void kit_given() { kit_there_ = true; }
    /// He has pressed the button at the end.
    void ends() { pressed_ = true; }
    /// "Return To Menu": he is up in the lobby, and it is still dark. What he had before is on him again at once, as alone, and he is out of
    /// this attempt. Its result he reads all the same.
    void gone_up();
    /// The game is about to go somewhere else, and takes along what he has on him.
    void leaves_scene() { clear(); }

    /// Before the game's scripts. `guest`: he is a guest in a session. Else what stands here is that of his last host, and goes. `here`: this
    /// scene is that of the world, or his own; else it goes in a moment, with all that is in it.
    void update(double now, bool guest, bool here);
    /// While this scene is that of the world, first: the targets, by what the registry says (Targets::told).
    void follow(double now, bool silent, Outbox&);
    /// After them, the same.
    void late(double now, double host_time, Outbox&);

    /// Whatever stands here of the host's goes as soon as he is free.
    void leave_world();
    /// It goes now, without the black: this feature stops here.
    void stop();
    void scene_gone();

    /// Number of the one that stands here for a host's sake; 0: none. Until it has gone nothing here may be judged or ended.
    u32 stands() const { return stands_; }
    bool borrowed() const { return stands_ != 0 || saved_; }
    Targets& targets() { return targets_; }
    bool at_rest() const;

private:
    static constexpr u32 kLeftOver = ~0u;  // `stands_`: that of a host who is gone. The next one counts from the beginning

    u32 wanted() const;
    /// The attempt that he is in, or that he has gone up from.
    u32 attempt() const { return stands_ ? stands_ : left_; }
    bool near() const;
    void hear(double now);
    void look(double now, Outbox&);
    void show_result();
    bool pass(double now);
    bool change();
    void take_away();
    void give_back();
    void go_home();
    void clear();

    CoursePort& port_;
    Targets targets_;
    Ride ride_;
    Shutters shutters_;
    rep::PeerId self_ = 0;

    std::vector<Course> told_;
    Course now_;           // the newest of them
    u32 stands_ = 0;
    u32 not_here_ = 0;     // number of one that could not be set up
    u32 left_ = 0;         // and of the one that he has gone up from
    int posts_ = 0;
    Pose room_;            // where the game puts the host

    // what he had before
    bool saved_ = false, armed_ = false;

    // the passage
    enum class Step : u8 { None, Hands, Kit } step_ = Step::None;
    double asked_at_ = -1, kit_until_ = 0;
    bool kit_there_ = false;

    bool barrier_ = false;  // still up here
    bool dead_ = false, bring_ = false;
    bool runs_ = false;     // the course says so here
    ShotCount counted_;     // that the host has heard of, or that do not count
    u8 posted_ = 0;         // posts with my hand on them, as the host has heard it
    bool tell_posts_ = false;  // all of them, whatever he has heard
    bool pressed_ = false;
    u32 last_ = 0, answered_ = 0;  // messages with acts of his
    u32 read_ = 0;          // number of the last result
    bool due_ = false;
    double due_since_ = 0;
};

}  // namespace coop::ranges
