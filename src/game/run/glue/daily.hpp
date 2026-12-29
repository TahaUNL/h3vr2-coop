// The page of the daily run in the host's hub, when he has had his run of today and others are here: see run/daily.hpp.
#pragma once

#include <optional>
#include <string>

#include "base/types.hpp"
#include "il2/guard.hpp"
#include "il2/runtime.hpp"

namespace game {
struct DailyRun_DailyRunInfo;
struct FacilityDailyRunScreen;
struct FacilityGameMode;
struct FacilityPanel;
}  // namespace game

namespace coop::run::glue {

/// The day that is played, for a run of this mode. kNoDay: it is no daily run. (The game has one place for the day, whoever begins such a run.)
i32 day_of(::game::FacilityGameMode* mode);

class DayPage {
public:
    /// Once per frame, while my player hosts and somebody else is in his game. `visit`: of the hub that stands. 0: another scene does.
    void others_are_here(u32 visit);
    /// The page is again as the game had it. Does nothing when nothing was changed.
    void give_back();

private:
    void label(::game::FacilityDailyRunScreen* page, bool again);

    il2::Handle<::game::FacilityPanel> panel_;
    u32 looked_in_ = 0;  // the visit in which it was looked for
    /// What the server has said, and we have put "not played" into it. Another object: it has said something new.
    il2::Handle<::game::DailyRun_DailyRunInfo> changed_;
    std::optional<std::string> begins_;  // what stood beside the lever before
};

void install_daily(Feature& feature);

}  // namespace coop::run::glue
