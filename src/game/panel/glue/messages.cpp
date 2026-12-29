#if defined(__ANDROID__)

#include "game/panel/glue/messages.hpp"

#include "game/letters/letters.hpp"

#include "gen/Footlong/ActivityTracker.hpp"
#include "gen/Footlong/ActivityTracker_ToastValue.hpp"
#include "gen/Footlong/RewardPopup.hpp"
#include "gen/Footlong/SavedActivity.hpp"
#include "gen/Footlong/Toast.hpp"
#include "gen/Unity.TextMeshPro/TextMeshProUGUI.hpp"
#include "gen/mscorlib/Queue_1.hpp"
#include "il2/runtime.hpp"

namespace coop::panel {

namespace {

/// Null while no scene stands, or in one that shows no messages.
::game::ActivityTracker* tracker() {
    ::game::ActivityTracker* t = ::game::ActivityTracker::_instance();
    // ShowingAny() asks all three.
    const bool whole = il2::alive(t) && il2::alive(t->toast().get()) && il2::alive(t->workOrderRewardPopup().get()) && il2::alive(t->levelRewardPopup().get());
    return whole ? t : nullptr;
}

}  // namespace

bool messages_are_free() {
    ::game::ActivityTracker* t = tracker();
    return t && t->toastQueue()->_size() == 0 && !t->ShowingAny();
}

void give_message(const Toasts::Toast& toast) {
    // Without an activity: the game does the same when a challenge was won.
    if (::game::ActivityTracker* t = tracker()) t->ShowToast(nullptr, toast.title, letters::ready(t->toast()->descriptionText(), toast.text), false);
}

}  // namespace coop::panel

#endif
