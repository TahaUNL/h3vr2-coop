// Heavy work in small pieces: building an item, a body, loading a prefab. The mod spends about two
// milliseconds per frame on it (more while the screen is black), the most urgent job first, and at
// least one step whenever something waits.
#pragma once

#include <functional>

#include "il2/guard.hpp"

namespace coop::mod {

using JobId = u32;  // 0: none

namespace work {

enum class Lives : u8 {
    World,    // forgotten when the world ends or the scene goes
    Session,
    Game,
};

/// Calls `step` after the updates of all features, in this frame and in later ones, until it returns
/// true. A step that returns false and has done nothing yet (still loading) is asked again in the next
/// frame. An exception ends the job (and is booked by the guard of `feature`); so does switching the
/// feature off. `urgency`: seconds of head start; a job that waits gains one per second, so nothing waits
/// for ever. A useful rule for things in the world: -distance in metres / 5.
JobId add(Feature& feature, const char* what, float urgency, std::function<bool()> step, Lives lives = Lives::World);
void set_urgency(JobId, float urgency);
/// Not from inside its own step. Unknown and finished jobs are ignored.
void cancel(JobId&);
bool pending(JobId);

}  // namespace work
}  // namespace coop::mod
