#include "game/ranges/timed.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

#include "base/log.hpp"
#include "base/mutation.hpp"
#include "game/applying.hpp"

namespace coop::ranges {

namespace {

constexpr u64 bit(int target) { return u64(1) << target; }

}  // namespace

const char* medal_name(u8 medal) {
    static const char* const names[] = {"Completed", "Bronze", "Silver", "Gold"};
    return names[medal & 3];
}

std::string words(const Timed& t) {
    if (t.phase != Timed::Phase::Completed) return "Failed.";
    char text[96];
    std::snprintf(text, sizeof text, "%s: %d %s in %.1f seconds.", medal_name(t.medal), int(t.points), int(t.points) == 1 ? "point" : "points", double(t.elapsed));
    return text;
}

// ---- host

void TimedHost::forget() {
    // The numbers go on, so that nobody takes the next one for one that he has seen.
    const u32 number = state_.number;
    state_ = {};
    state_.number = number;
    made_ = 0;
    has_result_ = false;
    news_ = true;  // also when nothing runs: by his first word the others know that he is there
}

void TimedHost::take_over(const Timed& said) {
    state_ = said;
    made_ = port_.running().made;
}

void TimedHost::ended(const Result& result) {
    if (state_.phase != Timed::Phase::Running) return;
    result_ = result;
    has_result_ = true;
}

bool TimedHost::look(double host_time) {
    using Phase = Timed::Phase;
    const Running now = port_.running();
    const bool ran = state_.phase == Phase::Running;
    if (now.on && (!ran || (now.made != made_ && !COOP_MUT("nobody_hears_of_a_retry")))) {
        // Started, or started again: "Retry" does it twice in one frame, and what counts is what stands at its end.
        const u32 number = state_.number + 1;
        state_ = {};
        state_.number = number;
        state_.phase = Phase::Running;
        state_.challenge = port_.challenge();
        state_.targets = u8(std::clamp(now.targets, 0, kMostTargets));
        state_.done = now.done;
        state_.began = host_time - now.elapsed;
        made_ = now.made;
        news_ = true;
        COOP_INFO("ranges: challenge %s has started, %d targets", state_.challenge.c_str(), now.targets);
    } else if (now.on && now.done != state_.done) {
        state_.done = now.done;
        news_ = true;
    } else if (!now.on && ran) {
        state_.phase = !has_result_ ? Phase::Dropped : result_.completed ? Phase::Completed : Phase::Failed;
        if (state_.phase == Phase::Completed) {
            state_.elapsed = result_.elapsed;
            state_.points = result_.points;
            state_.medal = u8(result_.medal & 3);
        }
        news_ = true;
        COOP_INFO("ranges: challenge %s is over: %s", state_.challenge.c_str(), words(state_).c_str());
    }
    if (now.on && std::abs(host_time - now.elapsed - state_.began) > kClockOff) {
        state_.began = host_time - now.elapsed;
        news_ = true;
    }
    has_result_ = false;
    return news_;
}

bool TimedHost::act(const Act& a) {
    // The one before may have ended it, or somebody has started it again.
    const Running now = port_.running();
    if (!now.on || now.made != made_ || (a.run != state_.number && !COOP_MUT("old_hits_count")) || a.target >= now.targets) return false;
    if ((now.done & bit(a.target)) && !COOP_MUT("hits_count_twice")) return false;
    // He gets the points and the medal, also when the last bullet was somebody else's.
    const game::Applying his(COOP_MUT("nobody_gets_the_medal") ? game::Applying::Credit::Nobody : game::Applying::Credit::LocalPlayer);
    port_.strike(a.target, a.at);
    return true;
}

// ---- guest

void TimedGuest::struck(int target, Vec3 at, Outbox& out, double now) {
    if (!shown_ || !whole_ || target < 0 || target >= int(asked_.size()) || (down_ & bit(target))) return;
    down_ |= bit(target);
    asked_[size_t(target)].ask(out.add({.what = Act::What::Timed, .target = u8(target), .run = shown_, .at = at}), now);
}

void TimedGuest::answered(u32 number) {
    for (Asked& a : asked_) a.answered(number);
}

void TimedGuest::begin() {
    shown_ = now_.number;
    down_ = 0;
    asked_.assign(now_.targets, {});
    const int targets = port_.set_up(now_.challenge);
    whole_ = targets == int(now_.targets);
    if (!whole_) {
        COOP_WARN("ranges: challenge %s has %d targets here and %d at the host", now_.challenge.c_str(), targets, int(now_.targets));
        port_.take_down();
        return;
    }
    bring_ = fresh_ = true;
    port_.say(port_.title(now_.challenge), "Shoot along, every hit counts.");
}

void TimedGuest::end() {
    if (whole_) port_.take_down();
    ride_.cancel();
    shown_ = 0;
    whole_ = bring_ = false;
    down_ = 0;
    asked_.clear();
}

void TimedGuest::update(double now, double host_time, bool silent) {
    using Phase = Timed::Phase;
    if (shown_ && now_.phase == Phase::None) end();
    // One after the other: an end must be read even if the next start has come with it.
    if (COOP_MUT("only_the_newest_counts") && told_.size() > 1) told_.erase(told_.begin(), told_.end() - 1);
    for (Timed& t : std::exchange(told_, {})) {
        now_ = std::move(t);
        if (!shown_ || (now_.number == shown_ && now_.phase == Phase::Running)) continue;
        const bool its_end = now_.number == shown_ && now_.phase != Phase::Dropped;
        end();
        if (its_end && !COOP_MUT("nobody_hears_the_result")) port_.say(port_.title(now_.challenge), words(now_));
    }
    // A challenge of his own, from before he came. Its end takes him up to the lobby, so the host's begins after it.
    if (!shown_ && port_.running().on && !COOP_MUT("his_own_goes_on")) {
        port_.take_down();
        return;
    }
    if (now_.phase != Phase::Running) return;
    const Body body = port_.body();
    if (!shown_) {
        // In his tube he sees nothing of it, and what he is given would wait for nobody.
        if (body == Body::Busy && !COOP_MUT("begins_in_the_tube")) return;
        begin();
    }
    if (!whole_) return;

    for (int i = 0; i < int(asked_.size()); i++) {
        const bool down = (now_.done & bit(i)) != 0;
        if (asked_[size_t(i)].waiting(now, silent) || down == ((down_ & bit(i)) != 0)) continue;
        const game::Applying others;
        port_.mark(i, down, !fresh_);
        down_ ^= bit(i);
    }
    fresh_ = false;

    if (body == Body::Dead) bring_ = true;  // he comes back in the lobby
    if (bring_ && body == Body::Free) {
        bring_ = false;
        if (Pose bay; port_.bay(bay)) ride_.to(stand_of(self_, bay));
    }
    ride_.update(now);

    if (now - clock_at_ >= kClockEvery) {
        clock_at_ = now;
        port_.show_clock(float(host_time - now_.began));
    }
}

void TimedGuest::leave_world() {
    told_.clear();
    now_ = {};
}

void TimedGuest::stop() {
    leave_world();
    if (shown_) end();
}

void TimedGuest::scene_gone() {
    whole_ = false;  // there is nothing left to take down
    ride_.forget();
    if (shown_) end();
}

bool TimedGuest::at_rest() const {
    const bool running = now_.phase == Timed::Phase::Running;
    return told_.empty() && running == shown() && (!whole_ || down_ == now_.done) &&
           std::all_of(asked_.begin(), asked_.end(), [](const Asked& a) { return a.message == 0; });
}

}  // namespace coop::ranges
