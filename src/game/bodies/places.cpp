#include "game/bodies/places.hpp"

#include "base/mutation.hpp"

namespace coop::bodies {

void FigurePlace::stop_work() {
    if (job_) stage_.cancel(job_);
    job_ = 0;
}

void FigurePlace::start_work(const Wish& wish) {
    finished_ = false;
    job_ = stage_.work("body of a player", wish.urgency, [this] { return finished_ = figure_->step(); });
}

bool FigurePlace::update(const Wish& wish, double now) {
    if (!wish.wanted) {
        drop();
        return false;
    }
    if (figure_ && figure_->gone()) drop();
    if (!figure_) {
        if (now < again_at_) return false;
        figure_ = stage_.figure(wish.as, wish.peer, wish.entity);
        if (!figure_) {
            again_at_ = now + 1;  // not in this scene, or not yet
            return false;
        }
        outfit_ = wish.outfit;
        // Better a body without clothes than none, if it is the clothes.
        figure_->dress(failures_ < 2 ? outfit_ : local::Player::no_clothes());
        start_work(wish);
        return false;
    }
    if (outfit_ != wish.outfit) {
        // The work may be in the middle of the old clothes: it goes on with the new ones.
        outfit_ = wish.outfit;
        figure_->dress(outfit_);
        if (finished_) start_work(wish);
        return false;
    }
    if (finished_) {
        job_ = 0;
        if (ready_) return false;
        failures_ = 0;
        return ready_ = true;
    }
    if (stage_.working(job_)) stage_.hurry(job_, wish.urgency);
    else failed(now);
    return false;
}

void FigurePlace::failed(double now) {
    drop();
    failures_ = std::min(failures_ + 1, 6);
    again_at_ = COOP_MUT("tries_without_pause") ? now : now + double(1 << failures_);
}

std::unique_ptr<Figure> FigurePlace::take() {
    stop_work();
    ready_ = finished_ = false;
    return std::move(figure_);
}

void FigurePlace::drop() {
    stop_work();
    ready_ = finished_ = false;
    figure_.reset();
}

}  // namespace coop::bodies
