// Where the game shows how it stands with a score: at the results of a daily run, and on its page in the hub. When something was not sent it
// says so there, and else what the game says stands as it was.
#pragma once

#include <array>
#include <string>

#include "game/scores/core.hpp"
#include "il2/runtime.hpp"

namespace game {
struct FacilityDailyRunStatus;
struct FacilityScoreboard;
struct GameObject;
struct LeaderboardDisplay;
struct TMP_Text;
}  // namespace game

namespace coop::scores::glue {

class Words {
public:
    explicit Words(const Core& core) : core_(core) {}

    /// The list has been filled, here or in the hub.
    void list_shown(::game::LeaderboardDisplay* list);
    /// The results of a daily run that brings him no experience stand: why.
    static void no_experience(::game::FacilityScoreboard* results);
    /// The page has been told what to say about the day that it shows.
    void day_shown(::game::FacilityDailyRunStatus* page, DayIs is);
    void scene_leaving();

private:
    const Core& core_;

    // Under the list of the results, in its place.
    il2::Handle<::game::LeaderboardDisplay> list_;
    il2::Handle<::game::TMP_Text> note_;

    // The words of the page before the first change.
    static constexpr size_t kTexts = 5;
    il2::Handle<::game::FacilityDailyRunStatus> page_;
    std::array<std::string, kTexts> before_;
};

}  // namespace coop::scores::glue
