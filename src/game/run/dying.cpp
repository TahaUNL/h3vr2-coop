#include "game/run/dying.hpp"

#include <algorithm>

#include "base/log.hpp"
#include "base/mutation.hpp"

namespace coop::run {

double Dying::back_in(const scene::Clock& clock) const {
    if (!dead_ || spared_) return 0;
    return wait_ == kNever ? kNever : std::max(died_at_ + wait_ - clock.now, 0.0);
}

void Dying::lie_down(const scene::Clock& clock, int number) {
    *this = {};
    dead_ = ours_ = true;
    died_at_ = clock.now;
    number_ = number;
    wait_ = kNever;
}

void Dying::update(const scene::Clock& clock, const Situation& s, scene::Port& port) {
    if (s.dead && !dead_) {
        dead_ = true;
        ours_ = back_again_ = spared_ = false;
        tries_ = 0;
        died_at_ = clock.now;
        number_ = s.counts ? s.before + 1 : 0;
        wait_ = wait_after(s.respawns, number_);
        COOP_INFO("run: dead (death %d of this level, %s%s)", number_, s.with_others ? "" : "alone, ", wait_ == kNever ? "out until the next one" : std::to_string(int(wait_)).append(" seconds").c_str());
    }
    // Somebody can also come in the half second before the game does something about it. It will not do it then.
    if (s.dead && !ours_ && s.with_others && (died_at_ == clock.now || !COOP_MUT("nobody_wakes_him"))) {
        ours_ = true;
        port.drop_everything();
    }
    if (!s.dead) {
        if (dead_ && tries_ > 0) back_again_ = true;
        dead_ = false;
        return;
    }
    if (s.waits && !COOP_MUT("his_thirty_seconds_go_on")) wait_ = std::min(wait_, kRespawn);
    spared_ = s.counts && number_ > 0 && number_ <= s.spared;
    if (!ours_ || !s.stays_here || s.resetting || back_in(clock) > 0) return;
    if (waking(clock) && !COOP_MUT("revives_every_frame")) return;
    tries_++;
    revived_at_ = clock.awake;
    port.revive();
}

}  // namespace coop::run
