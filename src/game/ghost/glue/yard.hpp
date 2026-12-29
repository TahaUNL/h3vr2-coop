// All ghosts of this machine, for the module that looks after them.
#pragma once

#include <string>

namespace coop {
struct Feature;
}

namespace coop::ghost::glue {

/// Errors of the ghosts are counted there, and their steps run on its account. Before the first ghost is made.
void begin_yard(Feature&);
/// Once: the hook by which cases are noticed that leave between two looks at a gun.
void hook_ejection(Feature&);
/// Once per frame, before the other features: whoever has something to build gets a place in the queue.
void look_after_yard();
/// Once per frame, after the other features: cases fly, small parts far away are not drawn.
void end_frame_of_yard(double now, float dt);
/// The objects of the scene are gone, or go now.
void clear_yard();
/// For the log.
void describe_yard(std::string& line);

}  // namespace coop::ghost::glue
