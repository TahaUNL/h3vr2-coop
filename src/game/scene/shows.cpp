#include "game/scene/shows.hpp"

#include <algorithm>

#include "base/mutation.hpp"

namespace coop::scene {

void Show::update(Life life, double played, double real, double wait) {
    wait_ = COOP_MUT("the_tube_works_after_ten_seconds") ? run::kRespawn : wait;
    since_ += played;
    really_since_ += real;
    if (!known_ || life != life_) {
        const bool wakes = life == Life::Waiting && life_ == Life::Dead;
        seen_ = known_;
        known_ = true;
        life_ = life;
        since_ = really_since_ = 0;
        certain_ = in_vain_ = false;
        if (birth_ && life == Life::Alive && !COOP_MUT("simply_stands_there")) {
            // Whatever has held the picture of him up: he can walk away now.
            pace_ = std::max(pace_, COOP_MUT("lags_behind_himself") ? 0.0 : (1 - double(birth_->out)) / kDrops);
        } else if (birth_ && life == Life::Arriving) {
            pace_ = (1 - double(birth_->out)) / kInTube;
        } else if (!wakes) {
            birth_.reset();
        }
        if (!birth_) tube_ = false;
    }
    if (!birth_) return;
    const bool before = life_ == Life::Dead || life_ == Life::Waiting;
    const double most = before ? kMostBefore : 1;
    double comes = played * pace_;
    // His time does not stretch with the world. When it gets faster again there is more time left than the tube takes: then he comes slower.
    if (life_ == Life::Dead && !COOP_MUT("hangs_there_half_out")) comes = std::min(comes, (most - double(birth_->out)) * real / (left() + real));
    birth_->out = float(std::min(double(birth_->out) + comes, most));
    waits_ = birth_->out >= float(most) && (before || !COOP_MUT("hangs_there_for_ever")) ? waits_ + played : 0;
    if (waits_ > kStuck) in_vain_ = true;
    if (in_vain_ || (birth_->out >= 1 && life_ == Life::Alive)) birth_.reset();
}

double Show::left() const { return std::max(wait_ + kWakes - really_since_, 0.0); }

bool Show::back_within(double played, double speed) const {
    return life_ == Life::Dead && ((birth_ && !COOP_MUT("not_expected_any_more")) || left() * speed <= played) && !COOP_MUT("comes_in_a_hurry");
}

void Show::comes_out_of(const Pose& exit) {
    certain_ = life_ == Life::Arriving;
    if (birth_ && distance(birth_->exit.p, exit.p) < 0.05f) return;
    birth_ = Birth{exit, 0};
    pace_ = certain_ ? 1 / kInTube : 1 / kBirth;
    waits_ = 0;
    tube_ = true;
}

bool Show::hides_body() const {
    switch (life_) {
        case Life::None:
        case Life::Waiting:
        case Life::Arriving: return !birth_;
        case Life::Leaving: return !seen_ || since_ >= kGrind;  // his head sinks in the stream until then
        case Life::Alive:
        case Life::Dead: return false;
    }
    return false;
}

float Show::grinder_height() const {
    if (since_ < kRise) return -kDepth * float(1 - since_ / kRise);
    if (since_ < kGrind) return 0;
    return -kDepth * float(std::min((since_ - kGrind) / (kGone - kGrind), 1.0));
}

}  // namespace coop::scene
