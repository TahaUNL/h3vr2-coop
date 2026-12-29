// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong/DailyRun_DailyRunExtension.hpp"
#include "gen/Footlong/DailyRun_DailyRunInfo.hpp"
#include "gen/Footlong/FacilityDailyRunScreen.hpp"
#include "gen/Footlong/FacilityGameMode.hpp"
#include "gen/Footlong/FacilityPanel.hpp"
#include "gen/Footlong/FacilityRun.hpp"
#include "gen/Unity.TextMeshPro/TMP_Text.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "il2/fast.hpp"
#include "il2/il2.hpp"

#include "game/run/glue/daily.hpp"

#include <optional>
#include <utility>

#include "base/log.hpp"
#include "base/mutation.hpp"
#include "game/run/daily.hpp"
#include "mod/module.hpp"

namespace coop::run {

namespace {
/// The last one of which the server has said that he has had it, and whose lever came out all the same. It never takes that back.
std::optional<i32> g_had;
}  // namespace

bool plays_day_again(i32 day) { return kDayAgain && g_had == day; }

namespace glue {

using ::game::DailyRun_DailyRunExtension;
using ::game::DailyRun_DailyRunInfo;
using ::game::FacilityDailyRunScreen;

namespace {

/// Of today, and as it stands: nothing is on its way that would write it anew.
bool shows_today(FacilityDailyRunScreen* page) { return !page->_loading() && page->_viewingDayOffset() == 0; }

void set(FacilityDailyRunScreen* page, DailyRun_DailyRunInfo* today, bool played) {
    today->played() = played;  // the game asks for this in every frame, and draws the lever in or lets it out
    if (shows_today(page) && page->_dailyInfo().get() == today) il2::fast::set_active(page->_startLabel(), !played);
}

}  // namespace

i32 day_of(::game::FacilityGameMode* mode) {
    return il2::alive(mode) && il2::is<DailyRun_DailyRunExtension>(mode->extension().get()) ? DailyRun_DailyRunExtension::CurrentDailyRunDayIndex() : kNoDay;
}

void DayPage::others_are_here(u32 visit) {
    if (visit == 0) return give_back();
    if (std::exchange(looked_in_, visit) != visit) {
        panel_.reset();
        changed_.reset();
        begins_.reset();
        for (::game::FacilityPanel* one : *il2::find_objects<::game::FacilityPanel>(true)) panel_ = one;
    }
    FacilityDailyRunScreen* const page = panel_.live() ? panel_->_dailyRunMenu().get() : nullptr;
    if (!il2::alive(page) || !shows_today(page)) return;
    DailyRun_DailyRunInfo* const today = page->_dailyInfo();
    if (changed_.get() != today) changed_.reset(), label(page, false);
    if (!today || changed_ || !today->played() || !lever_out(true, true)) return;
    COOP_INFO("run: he has had his run of day %d, and can begin it once more because he is not alone", today->dayIndex());
    changed_ = today;
    g_had = today->dayIndex();
    set(page, today, false);
    label(page, true);
}

/// Beside the lever stands what he gets when he pulls it. The page that he has turned to meanwhile has no such label.
void DayPage::label(FacilityDailyRunScreen* page, bool again) {
    if (again == begins_.has_value()) return;
    auto* const text = il2::get_component_in_children<::game::TMP_Text>(page->_startLabel(), true);
    if (text == nullptr) return;
    if (again) begins_ = il2::to_utf8(text->get_text());
    text->set_text(again ? std::string(kLeverAgain) : *begins_);
    if (!again) begins_.reset();
}

void DayPage::give_back() {
    if (changed_ && !COOP_MUT("the_lever_stays_out")) {
        FacilityDailyRunScreen* const page = panel_.live() ? panel_->_dailyRunMenu().get() : nullptr;
        if (il2::alive(page)) set(page, changed_.get(), true), label(page, false);
        else changed_->played() = true;
    }
    changed_.reset();
}

void install_daily(Feature& feature) {
    if constexpr (kDayAgain) {
        // The grinder has him, and this function would say that he has had his run of today. The server knows it. In our own book the day stands from here
        // on, also when the last friend has gone meanwhile.
        il2::Hook<DailyRun_DailyRunExtension::M::OnRunStart>::before(feature, [](DailyRun_DailyRunExtension*, ::game::FacilityRun*&, il2::Flow<void>& flow) {
            const i32 day = DailyRun_DailyRunExtension::CurrentDailyRunDayIndex();
            if (!plays_day_again(day) || COOP_MUT("he_is_marked_twice")) return;
            COOP_INFO("run: day %d once more", day);
            mod::app::use_day(day);
            mod::app::end_day(day);
            flow.skip();
        });
    }
}

}  // namespace glue

}  // namespace coop::run
