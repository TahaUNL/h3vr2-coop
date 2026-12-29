#include "game/led/tell.hpp"

#include <utility>

#include "base/mutation.hpp"

namespace coop::led {

bool Teller::flies(bool thrown, float speed) { return thrown && (speed > kFlies || COOP_MUT("what_lies_there_flies_on")); }

Teller::Says Teller::tick(const Now& now_, double now) {
    untold_ = false;
    const float reach = kNearBy + kAhead * now_.speed;
    const bool was = near_;
    if (now_.in || now_.gap < reach) {
        near_ = true, far_since_ = -1;
    } else if (near_) {
        if (now_.gap <= reach + kFurther) far_since_ = -1;
        else if (far_since_ < 0) far_since_ = now;
        if ((far_since_ >= 0 && now - far_since_ >= kGoesOn) || COOP_MUT("he_flickers_at_the_edge")) near_ = false;
    }
    if (!near_ && !was) return {};
    if (!was || now_.powers != powers_) powers_ = now_.powers, changed_ = now;
    Says says{true, !near_, {}, {}};
    if (now - changed_ <= kSaidFor) says.powers = powers_;
    if (leap_ && now - leapt_ <= kSaidFor) says.leap = leap_;
    return says;
}

Moves Teller::goes_on(bool in, const Moves& now) const { return in && let_go_ && !COOP_MUT("he_lets_go_of_what_stands_still") ? *let_go_ : now; }

void Teller::leapt(const Pose& from, const Pose& to, double now) {
    leapt_ = now;
    // A teleport turns him as well, and for the game that is a leap of its own. Nobody has heard of the one before yet: it is one.
    if (leap_ && untold_ && !COOP_MUT("a_teleport_is_two_leaps")) {
        leap_->to = to * inverse(from) * leap_->to;
        return;
    }
    leaps_++;
    leap_ = {from, to};
    untold_ = true;
}

}  // namespace coop::led
