#include "game/ranges/core.hpp"

#include <utility>

#include "base/log.hpp"
#include "base/mutation.hpp"
#include "game/schema.hpp"

namespace coop::ranges {

namespace {

constexpr const char* kTitle = "Co-op";

}  // namespace

// ---- who and where

Who Core::who() const {
    // Half a second longer than the session: what stands here is still the host's.
    if (course_along_.borrowed() && !COOP_MUT("free_when_the_session_ends")) return Who::Guest;
    if (!registry_) return Who::Alone;
    if (guest()) return Who::Guest;
    for (rep::PeerId p = 1; p < rep::kMaxPeers; p++)
        if (registry_->phase(p) != rep::PeerPhase::Absent) return Who::Host;
    return Who::Alone;
}

bool Core::in_play() const { return registry_ && stands_ && registry_->in_world() && (port_.of_this_world() || COOP_MUT("speaks_of_the_old_scene")); }

/// The entity of what belongs to nobody. There is one in every world, and it is the host's.
const rep::Entity* Core::board() const {
    const rep::Entity* found = nullptr;
    registry_->each(game::kRun, [&](rep::Entity& e) { found = found ? found : &e; });
    return found;
}

// ---- the scene

void Core::scene_stands(std::vector<Found> targets) {
    stands_ = true;
    targets_.set_scene(std::move(targets));
    dirty_ = true;
}

void Core::scene_gone() {
    stands_ = card_ = false;
    targets_.clear();
    kit_.clear();
    if (along_) along_->scene_gone();
    course_along_.scene_gone();
    course_.scene_gone();
}

void Core::before_leaving_scene() {
    if (registry_ && port_.lesson_runs() && !COOP_MUT("lessons_never_end")) port_.end_lesson();
    if (!stands_) return;
    course_.end_now();
    // The game writes down what he has on him while the next scene is loading: his own, and not what the course has lent him.
    if (!COOP_MUT("travels_with_the_kit")) course_along_.leaves_scene();
}

// ---- the session

void Core::session_started(rep::Replicator& registry) {
    registry_ = &registry;
    outbox_ = {};
    counts_ = {};
    if (guest()) along_ = std::make_unique<TimedGuest>(port_, registry.self());
    course_along_.session_starts(registry.self());
    world_opened();
}

void Core::session_ended(bool goes_on) {
    if (stands_) course_.end_now();
    // From now on nobody would look after the targets of the others, nor count their hits.
    if (goes_on && host() && in_play() && !COOP_MUT("leaves_them_waiting"))
        if (const rep::Entity* e = board()) {
            bytes_.clear();
            registry_->set_state(e->id, kTimedField, {});
            take_back_course(*e);
        }
    if (along_ && stands_) along_->stop();
    if (goes_on && stands_) course_along_.stop();
    along_.reset();
    registry_ = nullptr;
    world_opened();
}

/// Also on the host from inside a hook: nothing here speaks to the game.
void Core::world_opened() {
    targets_.forget();
    timed_.forget();
    if (along_) along_->leave_world();
    course_.forget();
    course_along_.leave_world();
    outbox_.drop();
    messages_.clear();
    answer_ = 0;
    dirty_ = course_dirty_ = true;
    course_said_ = 0;
    led_ = false;
}

void Core::spawned(const rep::Entity& e) {
    if (!guest() || e.kind != game::kRun) return;
    dirty_ = course_dirty_ = true;
    hear_timed(e);
    hear_course(e);
}

void Core::state_changed(const rep::Entity& e, rep::FieldId field) {
    if (!guest() || e.kind != game::kRun) return;
    if (field == kTimedField) hear_timed(e);
    else if (field == kCourseField) hear_course(e);
    else if (field >= kTargetField && field < kTargetField + kMostTargets) dirty_ = true;
    else if (field >= kCourseTargetField && field < kCourseTargetField + kMostTargets) course_dirty_ = true;
}

/// What was on its way to the host is lost, and everything is said once more.
void Core::resynced() {
    dirty_ = course_dirty_ = true;
    if (!guest()) return;
    outbox_.drop();
    targets_.answered(~0u);
    along_->answered(~0u);
    course_along_.lost();
    if (const rep::Entity* e = board()) {
        hear_timed(*e);
        hear_course(*e);
    }
}

void Core::read_board() {
    const rep::Entity* e = board();
    for (int i = 0; i < targets_.size(); i++) targets_.told(i, e ? e->state(rep::FieldId(kTargetField + i)) : Bytes{});
}

void Core::hear_timed(const rep::Entity& e) {
    const Bytes said = e.state(kTimedField);
    if (guest()) led_ = !said.empty();
    if (said.empty()) {
        if (along_) along_->told({});
        return;
    }
    Reader r(said);
    const Timed t = read_timed(r);
    if (!r.done()) COOP_WARN("ranges: what the host says about his challenge cannot be read");
    else if (along_) along_->told(t);
    else timed_.take_over(t);
}

void Core::hear_course(const rep::Entity& e) {
    const Bytes said = e.state(kCourseField);
    Course c;
    if (!said.empty()) {
        Reader r(said);
        c = read_course(r);
        if (!r.done()) {
            COOP_WARN("ranges: what the host says about his course cannot be read");
            c = {};
        }
    }
    if (!guest()) {
        if (c.number) course_.take_over(c.number);
        return;
    }
    course_said_ = c.number;
    course_dirty_ = true;
    course_along_.told(c);
}

void Core::event(Bytes bytes, rep::PeerId from) {
    if (!registry_) return;
    Reader r(bytes);
    const u32 number = u32(r.count(0xFFFFFFFF));
    if (guest()) {
        if (r.done() && from == rep::kHost) answer_ = std::max(answer_, number);
        return;
    }
    Message m{from, number, {}};
    while (r.ok() && r.remaining() > 0 && m.acts.size() < Outbox::kMost) {
        const Act a = read_act(r);
        if (r.ok()) m.acts.push_back(a);
    }
    if (!r.done()) COOP_WARN("ranges: a message of player %d cannot be read to the end", int(from));
    messages_.push_back(std::move(m));
}

// ---- frame

void Core::update(double now) {
    now_ = now;
    if (!stands_) return;
    if (!registry_) {
        // The session has ended while a course of the host's stood here.
        course_along_.update(now_, false, true);
        return;
    }
    if (card_ && port_.body() == Body::Free) {
        card_ = false;
        port_.put_card_away();
    }
    if (host()) {
        // He was a guest a moment ago: what stands here is still that of his last host, and goes as soon as he is on his feet.
        if (!COOP_MUT("stays_a_guest_in_his_own_game")) course_along_.update(now_, false, true);
        if (in_play()) hear_guests();
        return;
    }
    // Without a word from him what my player does to a target stays as it is, for as long as it takes.
    const bool silent = registry_->silent(rep::kHost) || (!led_ && !COOP_MUT("nobody_plays_without_him"));
    if (in_play()) {
        targets_.look(now_, &outbox_);
        if (const u32 number = std::exchange(answer_, 0)) {
            targets_.answered(number);
            along_->answered(number);
            course_along_.answered(number);
        }
        if (std::exchange(dirty_, false)) read_board();
        targets_.follow(now_, silent);
        along_the_course();
    }
    along_->update(now_, registry_->host_time(), silent);
    course_along_.update(now_, true, in_play());
    if (in_play()) send_acts();
}

void Core::late(double now) {
    now_ = now;
    if (!in_play()) return;
    if (host()) {
        catch_up();
        targets_.look(now_, nullptr);
        publish();
    } else {
        targets_.look(now_, &outbox_);
        course_along_.late(now_, registry_->host_time(), outbox_);
        send_acts();
    }
}

// ---- host

/// The registry can say something already: this feature was switched off for a while. What is wrong about it shows only
/// to somebody who knows it.
void Core::catch_up() {
    if (!std::exchange(dirty_, false) || COOP_MUT("does_not_read_what_it_has_said")) return;
    read_board();
    if (const rep::Entity* e = board()) {
        hear_timed(*e);
        hear_course(*e);
    }
}

void Core::hear_guests() {
    catch_up();
    if (messages_.empty()) return;
    const std::vector<Message> messages = std::exchange(messages_, {});
    targets_.look(now_, nullptr);
    look_at_the_course();
    for (const Message& m : messages)
        for (const Act& a : m.acts) {
            const bool timed = a.what == Act::What::Timed;
            const bool counts = timed ? timed_.act(a) : a.course ? course_.act(a, m.from) : targets_.act(a);
            if (timed && counts) timed_.look(registry_->host_time());  // it may have been the last one
            if (a.what == Act::What::End && counts) look_at_the_course();
            counts_.heard++;
            counts_.counted += counts;
        }
    // What came of it goes first, then the answer that it was done.
    targets_.look(now_, nullptr);
    publish();
    for (const Message& m : messages) {
        bytes_.clear();
        Writer w(bytes_);
        w.varint(m.number);
        registry_->send_event(rep::kNoEntity, game::kTargetHit, w.bytes(), rep::Audience::one(m.from), rep::Delivery::Ordered);
    }
}

void Core::publish() {
    const bool news = timed_.look(registry_->host_time()), of_a_course = look_at_the_course();
    course_.targets().look(now_, nullptr);
    if (!news && !of_a_course && targets_.at_rest() && course_.targets().at_rest()) return;
    const rep::Entity* e = board();
    if (!e) return;
    publish_course(*e);
    targets_.publish([&](int target, Bytes value) { return registry_->set_state(e->id, rep::FieldId(kTargetField + target), value); });
    if (!news) return;
    bytes_.clear();
    Writer w(bytes_);
    write(w, timed_.state());
    if (registry_->set_state(e->id, kTimedField, w.bytes())) timed_.published();
}

bool Core::look_at_the_course() {
    if (course_along_.stands()) return false;  // that is none of his own
    u8 here = 0, heard = 0;
    for (rep::PeerId p = 1; p < rep::kMaxPeers; p++) {
        if (registry_->phase(p) != rep::PeerPhase::InWorld) continue;
        here |= u8(1 << p);
        if (!registry_->silent(p)) heard |= u8(1 << p);
    }
    return course_.look(registry_->host_time(), here, heard);
}

/// What was said about the targets of the attempt before goes with the first word of the next: they appear together.
void Core::publish_course(const rep::Entity& e) {
    if (course_.news()) {
        bytes_.clear();
        if (course_.state().phase != Course::Phase::None) {
            Writer w(bytes_);
            write(w, course_.state());
        }
        std::vector<rep::FieldValue> fields{{kCourseField, bytes_}};
        if (course_.fresh())
            for (rep::FieldId n = kCourseTargetField; n < kCourseTargetField + kMostTargets; n++)
                if (!e.state(n).empty()) fields.push_back({n, {}});
        if (registry_->set_state(e.id, fields)) course_.published();
        else return;
    }
    course_.targets().publish([&](int target, Bytes value) { return registry_->set_state(e.id, rep::FieldId(kCourseTargetField + target), value); });
}

void Core::take_back_course(const rep::Entity& e) {
    course_.forget();
    course_.take_over(0);
    publish_course(e);
}

// ---- guest

/// The targets of the course that stands here, as far as the registry speaks of the same one.
void Core::along_the_course() {
    Targets& targets = course_along_.targets();
    const u32 number = course_along_.stands();
    if (!number || number != course_said_) return;
    if (std::exchange(course_dirty_, false) || std::exchange(course_read_, number) != number) {
        const rep::Entity* e = board();
        for (int i = 0; i < targets.size(); i++) targets.told(i, e ? e->state(rep::FieldId(kCourseTargetField + i)) : Bytes{});
    }
    course_along_.follow(now_, registry_->silent(rep::kHost), outbox_);
}

void Core::send_acts() {
    counts_.sent += outbox_.flush([&](Bytes message) {
        return registry_->send_event(rep::kNoEntity, game::kTargetHit, message, rep::Audience::host(), rep::Delivery::Ordered);
    });
}

void Core::challenge_target_struck(int target, Vec3 at) {
    if (guest() && in_play()) along_->struck(target, at, outbox_, now_);
}

Vec3 Core::give_out_at(const Pose& bay, Vec3 stock) const { return guest() ? on_table_of(registry_->self(), bay, stock) : stock; }

// ---- the game asks

bool Core::may(Wish wish) {
    const Answer a = answer(wish, who());
    if (!a.yes && a.text) refuse(a.text);
    return a.yes;
}

void Core::refuse(const char* text) {
    if (now_ - refused_at_ < kSayAgain && !COOP_MUT("says_it_every_time")) return;
    refused_at_ = now_;
    port_.say(kTitle, text);
}

/// Alone the scene would be loaded again after a death. With others there he comes back at his tube, and the card with
/// the result hangs out of reach.
bool Core::player_reset(const Chosen& c) {
    const End end = on_reset(c);
    if (end == End::PutCardAway) card_ = registry_ != nullptr;
    return end == End::AbandonTimed || end == End::AbandonCourse;
}

void Core::course_goes() {
    if (who() == Who::Alone) return;
    std::vector<ThingId> carried;
    port_.carried(carried);
    kit_.goes(carried);
}

bool Core::kit_reset(bool was_set_up) {
    std::vector<ThingId> carried;
    const Who w = who();
    if (w != Who::Alone && kit_.setting_up()) port_.carried(carried);
    Kit::Sweep sweep = kit_.sweep(w, carried);
    // The game's own sweep takes everything that lies in the scene. Here it is what my player has left in this hall, or his magazines would
    // pile up from attempt to attempt, and a gun of his own that he has let fall would be there twice in the end.
    if (w != Who::Alone && was_set_up && !COOP_MUT("the_bay_fills_up")) port_.lying_about(sweep.things);
    for (ThingId id : sweep.things) port_.destroy(id);
    return sweep.stock;
}

bool Core::at_rest() const {
    if (!registry_) return true;
    if (host()) return messages_.empty() && targets_.at_rest() && !course_.news() && course_.targets().at_rest() && course_along_.at_rest();
    return !dirty_ && outbox_.empty() && targets_.at_rest() && along_->at_rest() && course_along_.at_rest() &&
           (!course_along_.stands() || (!course_dirty_ && course_along_.stands() == course_said_));
}

}  // namespace coop::ranges
