#include "game/scene/arrival.hpp"

#include "base/mutation.hpp"

namespace coop::scene {

namespace {
/// The clock of whoever waits for a tube.
double patience(const Clock& clock) { return COOP_MUT("loses_patience_in_slow_motion") ? clock.awake : clock.played; }
}  // namespace

bool Arrival::time_to_go(const Clock& clock, const Situation& s) const {
    if (s.stay == Stay::Alone) return true;
    if (s.stay == Stay::Passing) return false;
    if (s.host) return !s.level || s.started;
    const auto over = [&](double since, double limit) { return clock.awake - since >= limit && !COOP_MUT("waits_for_ever"); };
    if (!s.in_world) return over(waiting_since_, kNoWorld) || COOP_MUT("comes_before_the_world");
    if (s.level && !s.started) return over(in_world_since_, kNoStart);
    if (s.out) return true;
    if (!s.place) return patience(clock) - started_since_ >= kNoPlace && tube_free_ && !COOP_MUT("waits_for_ever");
    if (!s.place->shared || COOP_MUT("nobody_waits_for_his_turn")) return true;
    return s.host_time >= s.place->from && tube_free_;
}

/// Out of a tube of his own at once. Where others come out too he waits for his turn, as when he came: the host gives him a new one when he
/// hears that he is back. If he does not, the tube is as good as free.
bool Arrival::time_to_come_back(const Clock& clock, const Situation& s) const {
    if (passing_) return false;
    if (has_place_ && !place_.shared) return true;
    if (!tube_free_) return false;
    if (!has_place_) return s.host_time >= s.turn || COOP_MUT("the_host_pushes_in");
    const bool given = place_.from != used_turn_ || COOP_MUT("his_old_turn_counts");
    return (given && s.host_time >= place_.from) || patience(clock) - again_since_ >= (given ? 2 * kNoRoom : kNoRoom);
}

void Arrival::judge(const Clock& clock, const Situation& s) {
    const bool first = !std::exchange(judged_, true);
    if (first || !waiting_) waiting_since_ = clock.awake;
    if (first || !s.in_world) in_world_since_ = clock.awake;
    if (first || !s.in_world || (s.level && !s.started)) started_since_ = patience(clock);
    // Before he wants to come out, and before it is his turn, nobody keeps him waiting.
    const bool waits = (busy() && s.host_time >= (s.place ? s.place->from : s.turn)) || COOP_MUT("impatient_before_his_turn");
    if (first || !s.tube_taken || !waits) taken_since_ = patience(clock);
    tube_free_ = !s.tube_taken || patience(clock) - taken_since_ >= kNoRoom;
    passing_ = s.stay == Stay::Passing;
    out_ = s.out;
    has_place_ = s.stay == Stay::World && !s.host && s.place;
    if (has_place_) place_ = *s.place;
    if (first || !(again_ || (s.wakes && !COOP_MUT("misses_a_turn_that_comes_soon")))) {
        again_since_ = patience(clock);
        used_turn_ = has_place_ ? place_.from : 0;
    }
    const bool once_more = again_ && !waiting_;
    const bool ready = once_more ? time_to_come_back(clock, s) : time_to_go(clock, s);
    // Nobody comes into a scene for the first time while its host cannot see it.
    if (first) host_sees_since_ = clock.awake - kOpens;
    if (first || !ready) ready_since_ = patience(clock);
    if (s.host_comes) host_sees_since_ = clock.awake;
    const bool seen = clock.awake - host_sees_since_ >= kOpens || patience(clock) - ready_since_ >= kNoRoom || COOP_MUT("comes_while_the_host_is_in_the_dark");
    go_ = ready && (seen || once_more || s.stay != Stay::World);
}

void Arrival::act(const Seen& seen, Port& port) {
    begun_ = false;
    if (seen.loading) return;
    const bool just_out = was_in_tube_ && !seen.in_tube;
    if (just_out) {
        came_out_ = true;
        way_back_set_ = false;  // the tube has written its own exit there
    }
    was_in_tube_ = seen.in_tube;
    // Two who share a tube must not meet before it: there the host stands, and the next one comes. It is still dark in this moment; whoever
    // hears of his place later stays where he has come out.
    if (came_out_ && !seen.in_tube && !way_back_set_ && has_place_ && place_.shared && !COOP_MUT("comes_back_in_the_tube")) {
        way_back_set_ = true;
        if (just_out && !COOP_MUT("stays_before_the_tube")) port.put_down(place_.back);
        port.set_return_point(place_.back);
    }
    if (waiting_ && in_level_ && (seen.level == LevelState::Playing || seen.level == LevelState::Finished)) waiting_ = false;

    if (seen.dead || seen.resetting || seen.in_tube) return;

    if (!go_ || (waiting_ ? in_level_ : !again_)) return;
    waiting_ = again_ = false;
    begun_ = true;
    port.enter_tube(has_place_ ? &place_ : nullptr);
}

bool Arrival::holds_spawn() {
    waiting_ = in_level_ = true;
    return !go_;
}

Arrival::Tube Arrival::asked() {
    if (!go_ && !in_level_) {
        waiting_ = true;
        return Tube::Wait;
    }
    waiting_ = again_ = false;
    if (out_ && in_level_ && !came_out_ && !COOP_MUT("a_tube_for_who_is_out")) {
        skipped_ = true;
        return Tube::None;
    }
    return has_place_ && !place_.shared ? Tube::Mine : Tube::Stock;
}

}  // namespace coop::scene
