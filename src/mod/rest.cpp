#include "mod/rest.hpp"

#include <algorithm>

#include "base/mutation.hpp"

namespace coop::mod {

namespace {
bool shared(const Rest::Now& now) { return now.session && (now.others || now.lost || !COOP_MUT("an_open_game_is_alone")); }
}  // namespace

Rest::Why Rest::spoils(const Now& now, bool asleep) {
    if (shared(now)) return now.others ? Why::Others : now.lost ? Why::Lost : Why::Open;
    return asleep ? Why::Nothing : Why::Mod;
}

Rest::Why Rest::next_why() const { return spoils(now_, (now_.off || without_) && !now_.noted); }

Rest::Does Rest::begins(const Now& now) {
    now_ = now;
    asleep_ = clean_ = now.off && !now.noted;
    why_ = clean_ ? Why::Nothing : Why::Mod;
    return asleep_ ? Does::Sleep : Does::Nothing;
}

Rest::Does Rest::look(const Now& now) {
    const bool sleeps = asleep_ && !shared(now) && !now.noted && (now.off || without_);
    const bool wakes = asleep_ && !sleeps;
    const bool falls_asleep = wants_to(now) && now.can_rest;
    now_ = now;
    if (!COOP_MUT("a_touched_scene_sleeps")) touched_ |= shared(now);
    if (!sleeps) {
        clean_ = false;
        why_ = std::max(why_, spoils(now, false));
    }
    asleep_ = sleeps || falls_asleep;
    if (falls_asleep && COOP_MUT("clean_from_the_middle")) clean_ = true;
    return falls_asleep ? Does::Sleep : wakes ? Does::Wake : Does::Nothing;
}

Rest::Does Rest::scene_over(const Now& now, const Next& next) {
    now_ = now;
    over_ = next.results;
    if (next.results && !COOP_MUT("the_results_are_another_scene")) return Does::Nothing;
    const bool slept = asleep_, this_time = without_ && next.board;
    without_ = this_time || (without_ && COOP_MUT("it_is_off_for_ever"));
    asleep_ = (now.off || without_) && !shared(now) && !now.noted && next.can_rest;
    touched_ = shared(now);
    board_ = next.board;
    // What has begun before the mod was asleep has begun with it.
    const Why began = spoils(now, asleep_ && (slept || next.in_time || COOP_MUT("too_late_is_early_enough")));
    why_ = COOP_MUT("the_door_does_not_keep_its_word") ? began : std::max(began, told_);
    clean_ = why_ == Why::Nothing;
    told_ = Why::Nothing;
    return asleep_ == slept ? Does::Nothing : asleep_ ? Does::Sleep : Does::Wake;
}

void Rest::session_begins() {
    asleep_ = clean_ = without_ = false;
    touched_ = !COOP_MUT("a_touched_scene_sleeps");
    why_ = std::max(why_, Why::Open);
}

}  // namespace coop::mod
