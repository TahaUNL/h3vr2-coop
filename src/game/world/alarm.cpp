#include "game/world/alarm.hpp"

#include <algorithm>
#include <cmath>

#include "base/mutation.hpp"
#include "game/applying.hpp"

namespace coop::world {

namespace {

constexpr double kAskPause = 1;      // seconds. Who stands in a beam trips it every frame
constexpr double kDrift = 0.5;       // the end moves by more than this (slow motion, a new alert): told again
constexpr float kLonger = 3;         // the client's own clock never ends it before the host does
constexpr double kHostIsGone = 10;   // seconds after the end that he had announced

}  // namespace

void Alarm::begin(rep::Replicator& registry, bool host) {
    registry_ = &registry;
    host_ = host;
    run_ = rep::kNoEntity;
    asked_by_ = rep::kNoPeer;
    cause_ = rep::kHost;
    known_ = false;
    told_ = {};
    shown_ = 0;
    noted_ = false;
}

void Alarm::leave(bool standing) {
    if (registry_ && !host_ && standing && shown_) {
        // It goes on for as long as it would have.
        const AlarmPort::Alarm a = port_.alarm();
        if (a.active) port_.set_alarm_left(std::max(a.left - kLonger, 0.1f));
    }
    registry_ = nullptr;
    run_ = rep::kNoEntity;
}

rep::Entity* Alarm::run() {
    rep::Entity* e = run_ == rep::kNoEntity ? nullptr : registry_->find(run_);
    if (!e) registry_->each(game::kRun, [&](rep::Entity& found) { e = &found; });
    run_ = e ? e->id : rep::kNoEntity;
    return e;
}

bool Alarm::may_start(bool has_position, Vec3 position, double now) {
    if (!registry_ || calling_) return true;
    if (game::Applying::foreign() && !COOP_MUT("shown_things_start_alarms")) return false;
    if (host_ || COOP_MUT("guests_run_alarms")) return true;
    if (now - asked_at_ >= kAskPause && registry_->in_world()) {
        asked_at_ = now;
        registry_->send_event(rep::kNoEntity, game::kAlarmAsk, Small(AlarmAsk{has_position, position}), rep::Audience::host(), rep::Delivery::Ordered);
    }
    return false;
}

void Alarm::asked(const AlarmAsk& ask, rep::PeerId who) {
    waiting_ = ask;
    asked_by_ = who;
}

/// Of all alarms of the level, also of those before my player has come into it.
void Alarm::note(u32 alarms) {
    if (alarms > 0 && !noted_ && !COOP_MUT("the_alarm_of_another_is_none_of_mine")) noted_ = port_.note_alarm();
}

bool Alarm::same(const AlarmState& a, const AlarmState& b) {
    return a.active == b.active && a.number == b.number && a.has_position == b.has_position && a.position == b.position && a.by == b.by &&
           (!a.active || std::fabs(a.ends - b.ends) <= kDrift);
}

void Alarm::late(double) {
    if (!registry_ || !host_) return;
    const rep::Entity* e = run();
    const AlarmPort::Alarm a = port_.alarm();
    if (!e || !a.there) return;
    AlarmState s = told_;
    if (a.active && (a.started != started_ || !told_.active)) {
        s.number++;
        s.by = a.started != started_ ? cause_ : rep::kHost;
        started_ = a.started;
    }
    cause_ = rep::kHost;
    s.active = a.active;
    s.has_position = a.active && a.has_position;
    s.position = s.has_position ? a.position : Vec3{};
    s.ends = a.active ? registry_->host_time() + a.left : 0;
    note(s.number);
    if (known_ && same(s, told_)) return;
    if (!registry_->set_state(e->id, game::run_state::kAlarm, Small(s))) return;
    told_ = s;
    known_ = true;
}

void Alarm::update(double) {
    if (!registry_) return;
    if (host_) {
        if (asked_by_ == rep::kNoPeer) return;
        // The game decides whether it counts: not within five seconds of the last one.
        const u32 before = port_.alarm().started;
        const game::Applying not_mine;
        calling_ = true;
        port_.alert(waiting_.has_position, waiting_.position);
        calling_ = false;
        if (port_.alarm().started != before) cause_ = asked_by_;
        asked_by_ = rep::kNoPeer;
        return;
    }
    const rep::Entity* e = run();
    AlarmState s;
    if (!e || !registry_->in_world() || !read(e->state(game::run_state::kAlarm), s)) return;
    const AlarmPort::Alarm a = port_.alarm();
    if (!a.there) return;
    note(s.number);
    const double left = s.ends - registry_->host_time();
    const game::Applying applying(s.by == registry_->self() || COOP_MUT("alarm_blames_everybody") ? game::Applying::Credit::LocalPlayer : game::Applying::Credit::Nobody);
    if (s.active && left > -kHostIsGone) {
        calling_ = true;
        if (!a.active || s.number != shown_) port_.show_alarm(s.has_position, s.position);
        calling_ = false;
        shown_ = s.number;
        port_.set_alarm_left(float(std::max(left, 0.0)) + kLonger);
    } else if (a.active) {
        port_.end_alarm();
    }
}

}  // namespace coop::world
