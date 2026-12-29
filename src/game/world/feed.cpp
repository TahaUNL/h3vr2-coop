#include "game/world/feed.hpp"

#include <algorithm>

#include "base/mutation.hpp"

namespace coop::world {

namespace {
constexpr int kMostRounds = 4;     // somebody takes a thing out, or throws one in, while we ask
constexpr double kPatience = 5;    // seconds
}  // namespace

bool may_press(std::span<const Whose> touching) {
    // Most of what hangs on buttons is a toggle: pressed on two machines it would be back where it was.
    return touching.empty() || std::any_of(touching.begin(), touching.end(), may_take) || COOP_MUT("friends_things_press_buttons");
}

void Recycler::pressed(double now) {
    now_ = now;
    if (waiting_) return;
    rounds_ = 0;
    since_ = now;
    go_on();
}

void Recycler::go_on() {
    items_.clear();
    port_.foreign(items_);
    if (items_.empty() || COOP_MUT("recycler_does_not_ask")) {
        waiting_ = 0;
        port_.run();
    } else if (++rounds_ > kMostRounds) {
        waiting_ = 0;
        port_.refuse();
    } else {
        // The answer can come from inside the call.
        waiting_ = ++ticket_;
        port_.claim(items_, waiting_);
    }
}

void Recycler::answered(u32 ticket, bool) {
    // Granted or not: look again. What was refused is in somebody's hand now and not in the chute.
    if (ticket && ticket == waiting_) go_on();
}

void Recycler::update(double now) {
    now_ = now;
    if (!waiting_ || now - since_ < kPatience) return;
    waiting_ = 0;
    port_.refuse();
}

}  // namespace coop::world
