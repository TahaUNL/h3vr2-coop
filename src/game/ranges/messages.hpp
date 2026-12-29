// What this feature says about targets, about the timed challenge and about a course of the practical range, and how it
// looks as bytes.
//
// kRun        state  kTimedField: Timed; none: the host does not look after the targets, his side of this feature is off or
//                    not there yet. kTargetField + n: target n of the scene, see Look; none: it looks as the scene was made
//                    kCourseField: Course; none: none is set up. kCourseTargetField + n: target n of it; none: as set up
// kTargetHit  client → host: a number that rises, then Acts
//             host → client: that number: everything up to it is done, and the registry says what came of it
#pragma once

#include <array>
#include <string>
#include <vector>

#include "base/bytes.hpp"
#include "base/math.hpp"
#include "game/schema.hpp"
#include "rep/types.hpp"

namespace coop::ranges {

/// Fields of the entity of the run, which is there in every scene (run::entity()).
inline constexpr rep::FieldId kTimedField = game::run_state::kTimed;
inline constexpr rep::FieldId kTargetField = game::run_state::kTarget;
inline constexpr rep::FieldId kCourseField = game::run_state::kCourse;
inline constexpr rep::FieldId kCourseTargetField = game::run_state::kCourseTarget;
inline constexpr int kMostTargets = game::run_state::kMostTargets;  // of a scene, of a challenge, and of a course

/// What kind of target it is. All of them are there on every machine because the scene has them.
enum class Class : u8 {
    Steel,   // SimpleRespawningBullseye: hit, it goes down and comes up again at the next place of its list
    Paper,   // PaperTarget and its PaperTargetDisplay: a sheet on a rail that keeps its last ten holes
    Scored,  // ComplexTarget: zones that glow once they were hit
    // only in a course:
    Falls,      // PopTarget, BreakableProp: hit once, it is down or in pieces until the course begins anew
    Forbidden,  // ComplexTarget that must not be hit: there every hit costs, so they are counted
};

/// A hole in a sheet, in steps that nobody can see (0.03 mm): what all machines have of it is the same bit by bit.
struct Hole {
    u16 x = 0, y = 0;    // at()
    u16 spread = 0;      // of a load of shot, spread_m()
    u8 score = 0;        // 255: the middle
    u8 bullets = 1;

    /// `at` and `spread` in metres, from the middle of the sheet; `score` from 0 to 1.
    static Hole of(Vec2 at, float spread, float score, int bullets);
    Vec2 at() const;
    float spread_m() const;
    float score_1() const;
    friend bool operator==(const Hole&, const Hole&) = default;
};

/// The two best zones that were hit: 1 for A, 2 for C, 3 for D, 0 for none. A target that must not be hit: 1 once it was.
constexpr u8 zones(int best, int second) { return u8(best | second << 2); }

/// All that can be seen of a target.
struct Look {
    static constexpr int kHoles = 10;  // the game keeps no more
    /// Steel: 0 where the scene has put it, else 1 + its place in the list; while it goes down already the next one.
    /// Paper: the stop on the rail that it is sent to. Scored: zones(). Falls: 1 once it is down. Forbidden: how many hits.
    u8 place = 0;
    u8 count = 0;                      // of holes
    std::array<Hole, kHoles> holes{};  // the newest last

    void add(const Hole&);
    friend bool operator==(const Look& a, const Look& b);
};

/// What my player has done to a target, or in a course.
struct Act {
    enum class What : u8 {
        Step,   // Steel, Falls: it has gone from `from` to `to`
        Rail,   // Paper: sent to `to`
        Hole,   // Paper: one more
        Clear,  // Paper: none any more
        Zones,  // Scored: these were hit
        Timed,  // a target of the timed challenge was hit
        // in a course:
        More,   // Forbidden: hit `to` times more
        Shots,  // he has fired `to` times, `from` of them outside of the marked places, the last one at `time`; and `struck` of his bullets
                // have met what falls, whether it fell or not
        Post,   // his hand is on post `target` (`to` = 1), or has left it
        End,    // he has pressed the button at the end
    };
    What what = What::Step;
    u8 target = 0;  // number in the scene, in the challenge, or in the course
    u8 from = 0, to = 0;
    Hole hole{};
    bool course = false;  // it is about the course
    u32 run = 0;    // Timed: Timed::number. Of a course: Course::number
    Vec3 at{};      // Timed: from the middle of the target, along the axes of the world, metres
    double time = 0;  // Shots: host time
    u8 struck = 0;
};

/// The timed challenge. The host plays it with the game's own code, the others have its targets and nothing else.
struct Timed {
    enum class Phase : u8 {
        None,
        Running,
        Completed,
        Failed,
        Dropped,  // over without a result
    };
    u32 number = 0;         // of this start
    Phase phase = Phase::None;
    std::string challenge;  // id of its ChallengeDefinition
    double began = 0;       // host time at which its clock stood at zero
    u8 targets = 0;
    u64 done = 0;           // bit n: target n was hit; numbered in the order in which the game makes them
    // Completed:
    float elapsed = 0;      // seconds on its clock
    i32 points = 0;
    u8 medal = 0;           // bronze, silver, gold: 1, 2, 3

    friend bool operator==(const Timed&, const Timed&) = default;
};

/// A course of the practical range. The host plays it with the game's own code and is judged by it. The others have set up
/// the same one, and everything that they do in it is done in his.
struct Course {
    enum class Phase : u8 {
        None,
        Ready,    // everybody is in the start room, and the barrier is up
        Running,
        Ending,   // somebody has pressed the button. What the others have hit before they heard of it still counts
        Completed,
        Failed,
        Dropped,  // over without a result
    };
    static constexpr int kMostPosts = 8;

    u32 number = 0;      // of this attempt
    Phase phase = Phase::None;
    std::string course;  // id of its ChallengeDefinition
    u8 mode = 0;         // as in the game: 0 with one's own guns, 1 with the kit
    u8 targets = 0;
    u8 posts = 0;        // bit n: somebody's hand is on post n
    // Completed:
    float elapsed = 0;   // the last shot of all, seconds on its clock
    i32 points = 0;
    u8 medal = 0;        // as in Timed

    friend bool operator==(const Course&, const Course&) = default;
};

void write(Writer&, const Look&);
void write(Writer&, const Act&);
void write(Writer&, const Timed&);
void write(Writer&, const Course&);
/// The Reader fails when it is damaged or says something impossible.
Look read_look(Reader&);
Act read_act(Reader&);
Timed read_timed(Reader&);
Course read_course(Reader&);

}  // namespace coop::ranges
