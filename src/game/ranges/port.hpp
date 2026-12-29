// What the decisions of this feature (core.hpp) need from the game. The glue does it with the game's classes, the tests
// with a made-up range. Nothing here decides anything, and nothing here throws: what goes wrong in the game is booked by
// the glue. Everything is in world space unless it says otherwise.
#pragma once

#include <vector>

#include "game/ranges/course.hpp"
#include "game/ranges/rules.hpp"
#include "game/ranges/targets.hpp"
#include "game/ranges/timed.hpp"

namespace coop::ranges {

class Port : public TargetPort, public TimedPort, public CoursePort {
public:
    virtual ~Port() = default;

    /// The scene that stands here is the one of the world. The host opens the next world while the old scene still stands for a moment.
    virtual bool of_this_world() = 0;

    // ---- the kit of the practical range
    /// Guns, magazines and attachments that my player has in his hands, his slots and his bags, and whatever else is in his hands.
    virtual void carried(std::vector<ThingId>& out) = 0;
    /// Guns, magazines and attachments that are his, lie in the hall of the course that is asked and are on nobody.
    virtual void lying_about(std::vector<ThingId>& out) = 0;
    /// Not if it belongs to somebody else by now. It can be gone already.
    virtual void destroy(ThingId) = 0;

    // ---- the result of a challenge
    /// ChallengeScoreCard.DismissCard, if there is one: the game tidies up, gives the player back what he had before, and
    /// takes him to the panel.
    virtual void put_card_away() = 0;

    // ---- lessons
    /// One has begun and is not over: it has changed settings, and has not given them back.
    virtual bool lesson_runs() = 0;
    /// SL_Lesson.ExitLesson: the settings are as before, its things are gone, my player stays where he is.
    virtual void end_lesson() = 0;
};

}  // namespace coop::ranges
