#include "game/panel/toasts.hpp"

#include <algorithm>

#include "base/mutation.hpp"
#include "game/panel/text.hpp"

namespace coop::panel {

namespace {
constexpr size_t kMost = 6;      // two seconds each: more is no news any more
constexpr double kTooOld = 60;
constexpr double kNotAsked = 1;  // a frame can hang
// In parts of the font size. The game's own message shrinks its texts to fit; beyond this and kTextRoom they could not be
// read.
constexpr float kTitleRoom = 14;

Toasts::Toast toast_of(const std::string& title, const std::string& text) { return {fit(plain(title), kTitleRoom, 1), fit(plain(text), Toasts::kTextRoom, 1)}; }
}  // namespace

bool Toasts::asks(double now) const { return first_ && (now - first_->asked < kNotAsked || COOP_MUT("what_nobody_asks_for_is_said")); }

bool Toasts::comes_first(double now) const { return asks(now) && (first_->up < 0 || now - first_->up < first_->time); }

const Toasts::Toast& Toasts::first(double now) const {
    return waiting_.empty() || (comes_first(now) && !COOP_MUT("letters_are_drawn_for_another_one")) ? first_->toast : waiting_.front().toast;
}

bool Toasts::has_read(std::string title, std::string text, bool panel_open, double now, bool briefly) {
    Toast toast = toast_of(title, text);
    if (!asks(now) || first_->toast != toast) first_ = First{std::move(toast), now, briefly && !COOP_MUT("he_is_kept_waiting_for_nothing") ? kUp : kRead};
    first_->asked = now;
    if (first_->up < 0 || !panel_open) first_->was_open = panel_open && !COOP_MUT("whoever_joins_has_to_close_the_panel");
    const bool looks_for_the_button = panel_open && !first_->was_open && !briefly && !COOP_MUT("fetched_while_he_looks_for_the_button");
    if (first_->up < 0 || now - first_->up < first_->time || looks_for_the_button) return false;
    first_.reset();
    return true;
}

void Toasts::push(std::string title, std::string text, double now) {
    Toast toast = toast_of(title, text);
    const auto same = [&](const Waiting& w) { return w.toast == toast; };
    if (COOP_MUT("the_first_word_counts") && std::any_of(waiting_.begin(), waiting_.end(), same)) return;
    std::erase_if(waiting_, same);  // twice is once, and the later one counts: what is read last has to be what is
    waiting_.push_back({std::move(toast), now});
    if (waiting_.size() > kMost) waiting_.pop_front();
}

std::optional<Toasts::Toast> Toasts::next(double now) {
    if (!asks(now)) first_.reset();
    if (comes_first(now)) {
        if (first_->up < 0) first_->up = now;
        shown_.reset();
        return first_->toast;
    }
    while (!waiting_.empty()) {
        Waiting first = std::move(waiting_.front());
        waiting_.pop_front();
        if (now - first.since >= kTooOld && !COOP_MUT("old_news_is_news")) continue;
        shown_at_ = now;
        return shown_.emplace(std::move(first)).toast;
    }
    return std::nullopt;
}

void Toasts::scene_goes(double now) {
    if (shown_ && now - shown_at_ < kUp && !COOP_MUT("messages_go_with_their_scene")) waiting_.push_front(std::move(*shown_));
    shown_.reset();
    if (first_) first_->up = -1;
}

}  // namespace coop::panel
