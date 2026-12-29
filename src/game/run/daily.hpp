// The daily run with others, for a host who has had his run of today already. The makers' server lets everybody begin it once a day. Alone that holds; as long
// as somebody else is in his game the lever comes out all the same, because the others can only come along with him. Nothing of it is sent, and the server
// hears nothing of it (docs/SCENES.md, 3).
#pragma once

#include "base/types.hpp"

namespace coop::run {

/// Which day it is that a daily run is of, as DailyRun counts them. kNoDay: it is none.
inline constexpr i32 kNoDay = -1;
constexpr bool is_day(i64 number) { return number >= 0 && number <= 1'000'000; }

/// False: he cannot begin it again, and on such a day there is none together.
inline constexpr bool kDayAgain = true;

/// The lever on the page of today. `played`: the server says that he has had his run.
constexpr bool lever_out(bool played, bool others_here, bool again = kDayAgain) { return !played || (others_here && again); }

/// Beside the lever then, in place of "PULL LEVER TO BEGIN": it brings him no experience (decided 12-27). Whoever has ticked the sheet away reads it as well.
inline constexpr const char* kLeverAgain = "PLAY AGAIN, NO EXPERIENCE";

/// The run that begins now, or that he is about to begin, is one of a day of which the server says that he has had it. Whoever sends or shows something
/// about it asks this.
bool plays_day_again(i32 day);

}  // namespace coop::run
