#include "mod/modules.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

#include "base/log.hpp"
#include "base/mutation.hpp"
#include "mod/clock.hpp"
#include "mod/work_queue.hpp"

namespace coop::mod {

namespace {

constexpr double kSlow = 0.004;  // one call this long is worth a line
constexpr double kReportEvery = 10;

bool same_name(std::string_view a, std::string_view b) {
    auto low = [](char c) { return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c; };
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [&](char x, char y) { return low(x) == low(y); });
}

}  // namespace

const char* reason(Off off) {
    switch (off) {
        case Off::No: return "";
        case Off::Setting: return "left off in coop.cfg";
        case Off::Crashed: return "crashed the game";
        case Off::CrashedAgain: return "crashed the game twice";
        case Off::Unfit: return "does not fit this version of the game";
        case Off::Errors: return "too many errors";
    }
    return "";
}

// ---- calls

template <class F>
bool Modules::call(Slot& slot, const char* what, F&& f) {
    Feature& feature = slot.module->feature;
    if (!feature.on()) return false;
    const u32 before = at_work_ ? *at_work_ : 0;
    if (at_work_) *at_work_ = slot.number;
    const double begin = seconds();
    const bool ran = guard(feature, what, f);
    const double took = seconds() - begin;
    if (at_work_) *at_work_ = before;
    slot.in_frame += took;
    if (took > kSlow && !black_ && begin >= slot.next_report) {
        slot.next_report = begin + kReportEvery;
        COOP_WARN("slow: %s: %s took %.1f ms", feature.name, what, took * 1e3);
    }
    return ran;
}

/// Also when the feature is off or asleep: what it has borrowed must come back. Its hooks and guards work meanwhile.
template <class F>
void Modules::clean(Slot& slot, const char* what, F&& f) {
    const Stir stir;
    Feature& feature = slot.module->feature;
    const Feature::State before = feature.state;
    feature.state = Feature::State::On;
    call(slot, what, f);
    if (before != Feature::State::On) feature.state = before;
}

template <class F>
void Modules::for_kind(rep::Kind kind, const char* what, F&& f) {
    for (Slot& slot : slots_)
        if (slot.session && (slot.kinds >> (kind & 63) & 1)) call(slot, what, [&] { f(*slot.module); });
}

template <class F>
void Modules::for_session(const char* what, F&& f) {
    for (Slot& slot : slots_)
        if (slot.session) call(slot, what, [&] { f(*slot.module); });
}

// ---- the list

void Modules::insert(std::unique_ptr<Module> module, const void* tag) {
    if (!module) return;
    Slot slot;
    slot.tag = tag;
    for (const rep::Kind kind : module->kinds) slot.kinds |= u64(1) << (kind & 63);
    slot.module = std::move(module);
    slots_.push_back(std::move(slot));
}

size_t Modules::index_of(std::string_view name) const {
    size_t i = 0;
    while (i < slots_.size() && !same_name(slots_[i].module->feature.name, name)) i++;
    return i;
}

Module* Modules::find(const void* tag) const {
    for (const Slot& slot : slots_)
        if (slot.tag == tag && tag != nullptr) return slot.module.get();
    return nullptr;
}

bool Modules::works(std::string_view name) const {
    const size_t i = index_of(name);
    return i < slots_.size() && slots_[i].on();
}

Modules::State Modules::state(size_t index) const {
    const Slot& slot = slots_[index];
    const bool on = COOP_MUT("asleep_is_switched_off") ? slot.on() : slot.switched_on();
    const Off off = !on && slot.off == Off::No ? Off::Errors : slot.off;
    return {slot.module->feature.name, off, slot.module->feature.last_error, slot.install != Slot::Install::Failed, slot.crashed};
}

bool Modules::switch_off(std::string_view name, Off why) {
    const size_t i = index_of(name);
    if (i == slots_.size()) return false;
    slots_[i].module->feature.set_on(false);
    slots_[i].off = why;
    return true;
}

bool Modules::switch_on(std::string_view name) {
    const size_t i = index_of(name);
    if (i == slots_.size() || slots_[i].install == Slot::Install::Failed) return false;
    Slot& slot = slots_[i];
    if (!slot.switched_on()) slot.anew = true;
    slot.module->feature.set_on(true);
    slot.off = Off::No;
    return true;
}

// ---- life

/// Tells a feature what separates what it knows from what is.
void Modules::bring(Slot& slot) {
    if (slot.sleeps() && !COOP_MUT("asleep_is_switched_off")) return;  // it hears everything when it wakes up
    Feature& feature = slot.module->feature;
    if (!feature.on() || slot.anew) {
        const bool keeps = COOP_MUT("switched_off_keeps_everything");
        const app::Role role = role_;
        role_ = app::Role::None;  // for this one it is over
        if (slot.session && !keeps) clean(slot, "session_ended", [&] { slot.module->session_ended(); });
        role_ = role;
        if (slot.scene && !keeps) clean(slot, "scene_leaving", [&] { slot.module->scene_leaving(); });
        slot.session = slot.world = slot.scene = slot.anew = false;
        queue_.forget(feature);
    }
    if (!feature.on()) {
        if (slot.off == Off::No) slot.off = Off::Errors;  // the breaker did it
        return;
    }
    if (slot.install == Slot::Install::Open) {
        if (!call(slot, "install", [&] { slot.module->install(); })) {
            slot.install = Slot::Install::Failed;
            feature.set_on(false);
            slot.off = Off::Unfit;
            COOP_ERROR("%s cannot run here and stays off", feature.name);
            return;
        }
        slot.install = Slot::Install::Done;
    }
    bool missed_the_world = false;
    if (role_ != app::Role::None && !slot.session) {
        slot.session = true;
        slot.numbers_told.clear();
        call(slot, "session_started", [&] { slot.module->session_started(); });
        if (world_ && !slot.world) {  // or it has opened it itself just now
            slot.world = missed_the_world = true;
            call(slot, "world_opened", [&] { slot.module->world_opened(); });
        }
    }
    if (scene_ && !slot.scene) {
        slot.scene = true;
        call(slot, "scene_ready", [&] { slot.module->scene_ready(); });
    }
    if (missed_the_world) call(slot, "resynced", [&] { slot.module->resynced(); });
}

void Modules::install() {
    for (Slot& slot : slots_) bring(slot);
}

void Modules::look_after(const Frame& frame) {
    for (Slot& slot : slots_) bring(slot);
    if (g_bolt.shut) doze(frame);
}

void Modules::session_started(app::Role role, rep::Replicator& registry) {
    role_ = role;
    registry_ = &registry;
    world_ = false;
    for (Slot& slot : slots_) bring(slot);
}

bool Modules::ready_to_leave() {
    bool all = true;
    for (Slot& slot : slots_) {
        bool yes = true;
        if (slot.session && call(slot, "ready_to_leave", [&] { yes = slot.module->ready_to_leave(); })) all &= yes;
    }
    return all;
}

void Modules::session_ended() {
    if (!COOP_MUT("role_stays_to_the_end")) role_ = app::Role::None;  // from here on every hook lets the game do what it always does
    if (COOP_MUT("registry_goes_first")) registry_ = nullptr;
    world_ = false;
    queue_.end(work::Lives::Session);
    for (Slot& slot : slots_) {
        if (!slot.session) continue;
        clean(slot, "session_ended", [&] { slot.module->session_ended(); });
        slot.session = slot.world = false;
    }
    role_ = app::Role::None;
    registry_ = nullptr;
}

void Modules::scene_ready() {
    scene_ = true;
    for (Slot& slot : slots_) {
        slot.watches = slot.sleeps();
        bring(slot);
    }
}

void Modules::scene_leaving() {
    scene_ = false;
    queue_.end(work::Lives::World);
    for (Slot& slot : slots_) {
        if (!slot.scene) continue;
        clean(slot, "scene_leaving", [&] { slot.module->scene_leaving(); });
        slot.scene = false;
    }
}

// ---- asleep

bool Modules::can_rest(bool between) {
    bool all = true;
    for (Slot& slot : slots_) {
        bool yes = true;
        if (!slot.module->feature.awake_always && slot.install == Slot::Install::Done) call(slot, "can_rest", [&] { yes = slot.module->can_rest(between); });
        all &= yes;
    }
    return all || COOP_MUT("sleeps_in_the_tube");
}

void Modules::sleep() {
    for (Slot& slot : slots_) {
        if (slot.module->feature.awake_always) continue;
        if (std::exchange(slot.scene, false)) clean(slot, "scene_leaving", [&] { slot.module->scene_leaving(); });
        slot.restless = slot.install == Slot::Install::Done;
        slot.watches = scene_;
    }
    g_bolt.shut = true;
    g_bolt.passed = 0;
    if (!COOP_MUT("jobs_go_on")) queue_.forget_sleepers();
    doze({});
}

void Modules::wake() {
    if (!g_bolt.shut) return;
    g_bolt.shut = false;
    for (Slot& slot : slots_) slot.restless = slot.watches = false;
    for (Slot& slot : slots_) bring(slot);
}

/// The last one rests first, and each only when all behind it are done: what they still hold may belong to it. One that fails is done
/// with it. None of this counts as running past the bolt.
void Modules::doze(const Frame& frame) {
    const u64 passed = g_bolt.passed;
    for (size_t i = slots_.size(); i-- > 0;) {
        Slot& slot = slots_[i];
        if (!slot.restless) continue;
        slot.restless = false;
        clean(slot, "rest", [&] { slot.restless = !slot.module->rest(); });
        if (slot.restless && !COOP_MUT("all_rest_at_once")) break;
    }
    for (Slot& slot : slots_) {
        if (!slot.watches || !slot.switched_on() || slot.install != Slot::Install::Done || !scene_ || frame.number == 0) continue;
        slot.watches = false;
        clean(slot, "watch", [&] { slot.watches = !slot.module->watch(frame); });
    }
    g_bolt.passed = passed;
}

// ---- frame

void Modules::update(const Frame& frame) {
    black_ = frame.black;
    for (Slot& slot : slots_)
        if (slot.install == Slot::Install::Done) call(slot, "update", [&] { slot.module->update(frame); });
}

void Modules::fixed(const Frame& frame) {
    for (Slot& slot : slots_)
        if (slot.install == Slot::Install::Done) call(slot, "fixed", [&] { slot.module->fixed(frame); });
}

void Modules::late(const Frame& frame) {
    for (Slot& slot : slots_) {
        if (slot.install == Slot::Install::Done) call(slot, "late", [&] { slot.module->late(frame); });
        slot.sum += slot.in_frame;
        slot.most = std::max(slot.most, slot.in_frame);
        slot.in_frame = 0;
    }
    frames_++;
}

bool Modules::run(const Module& module, const char* what, const std::function<void()>& f) {
    for (Slot& slot : slots_)
        if (slot.module.get() == &module) return call(slot, what, f);
    return false;
}

bool Modules::ask(std::string_view name, const char* what, const std::function<void()>& f) {
    const size_t i = index_of(name);
    if (i == slots_.size()) return f(), true;
    if (COOP_MUT("questions_sleep_too")) return call(slots_[i], what, f);
    const Stir stir(&slots_[i].module->feature);
    return call(slots_[i], what, f);
}

bool counts_something(const std::string& numbers) { return numbers.find_first_of("123456789") != numbers.npos; }
/// Whoever has nothing to count, or nothing new since the last time, has nothing to say. But that it is nothing any more he says once.
bool says_something(const std::string& own, const std::string& before) {
    return own != before && (counts_something(own) || (counts_something(before) && !COOP_MUT("nobody_says_that_all_are_gone")));
}

/// `brief`: for the short log, which leaves out how long those take that say nothing else. "slow: …" stands in it when one takes long.
std::vector<std::string> Modules::numbers(bool brief) {
    std::vector<std::string> lines;
    double rest = 0, rest_at_most = 0;
    int unsaid = 0;
    for (Slot& slot : slots_) {
        std::string own;
        if (slot.session) guard(slot.module->feature, "numbers", [&] { slot.module->numbers(own); });
        if (own.empty() && slot.session) own = "nothing";
        const Feature& feature = slot.module->feature;
        const double usual = frames_ ? slot.sum / double(frames_) : 0;
        const u32 errors = feature.errors - slot.errors_told;
        const bool off = !slot.switched_on();
        const bool counts = (slot.session && says_something(own, slot.numbers_told)) || COOP_MUT("everybody_says_his_numbers");
        slot.numbers_told = own;
        if (counts || (usual > 50e-6 && !brief) || errors > 0 || (off && !brief)) {
            char text[160];
            std::snprintf(text, sizeof text, "%s: %.2f ms a frame, %.1f at most", feature.name, usual * 1e3, slot.most * 1e3);
            std::string line = text;
            if (errors > 0) line += ", errors " + std::to_string(errors);
            if (off) line += ", off";
            if (counts) line += "; " + own;
            lines.push_back(std::move(line));
        } else if (usual > 0) {
            rest += usual, rest_at_most = std::max(rest_at_most, slot.most), unsaid++;
        }
        slot.sum = slot.most = 0;
        slot.errors_told = feature.errors;
    }
    frames_ = 0;
    if (rest >= 5e-6 && !brief && !COOP_MUT("the_small_ones_are_forgotten")) {  // alone these are many
        char text[120];
        std::snprintf(text, sizeof text, "the rest of the mod: %.2f ms a frame, %.1f at most; %d features", rest * 1e3, rest_at_most * 1e3, unsaid);
        lines.push_back(text);
    }
    return lines;
}

// ---- questions

std::vector<rep::KindRules> Modules::rules() const {
    std::vector<rep::KindRules> all;
    for (const Slot& slot : slots_)
        for (const rep::KindRules& r : slot.module->rules()) all.push_back(r);
    return all;
}

bool Modules::pose_of(rep::EntityId id, int part, Pose& out) {
    const rep::Entity* entity = registry_ ? registry_->find(id) : nullptr;
    if (entity == nullptr) return false;
    for (Slot& slot : slots_) {
        if (!(slot.kinds >> (entity->kind & 63) & 1)) continue;
        bool found = false;
        Pose pose;
        if (call(slot, "pose_of", [&] { found = slot.module->pose_of(*entity, part, pose); }) && found) {
            out = pose;
            return true;
        }
    }
    return false;
}

bool Modules::identify(::game::Collider* collider, Identity& out) {
    if (collider == nullptr) return false;
    for (Slot& slot : slots_) {
        bool found = false;
        Identity identity;
        if (call(slot, "identify", [&] { found = slot.module->identify(collider, identity); }) && found) {
            out = identity;
            return true;
        }
    }
    return false;
}

// ---- rep::Listener

void Modules::world_opened() {
    world_ = true;
    queue_.end(work::Lives::World);
    for (Slot& slot : slots_) {
        if (!slot.session) continue;
        slot.world = true;
        call(slot, "world_opened", [&] { slot.module->world_opened(); });
    }
}

void Modules::resynced() {
    for_session("resynced", [](Module& m) { m.resynced(); });
}

void Modules::spawned(rep::Entity& e) {
    for_kind(e.kind, "spawned", [&](Module& m) { m.spawned(e); });
}
void Modules::despawned(rep::Entity& e) {
    for_kind(e.kind, "despawned", [&](Module& m) { m.despawned(e); });
}
void Modules::owner_changed(rep::Entity& e, rep::PeerId before, Bytes args) {
    for_kind(e.kind, "owner_changed", [&](Module& m) { m.owner_changed(e, before, args); });
}
void Modules::state_changed(rep::Entity& e, rep::FieldId field) {
    for_kind(e.kind, "state_changed", [&](Module& m) { m.state_changed(e, field); });
}
void Modules::streamed(rep::Entity& e, rep::FieldId field) {
    for_kind(e.kind, "streamed", [&](Module& m) { m.streamed(e, field); });
}

bool Modules::names(const Slot& slot, std::span<rep::Entity* const> group) {
    return std::any_of(group.begin(), group.end(), [&](const rep::Entity* e) { return slot.kinds >> (e->kind & 63) & 1; });
}

void Modules::refused(std::span<rep::Entity* const> group, Bytes args) {
    for (Slot& slot : slots_)
        if (slot.session && names(slot, group)) call(slot, "refused", [&] { slot.module->refused(group, args); });
}

void Modules::event(rep::Entity* about, rep::EventKind kind, Bytes bytes, rep::PeerId from, double time) {
    for (Slot& slot : slots_) {
        const auto& named = slot.module->events;
        if (!slot.session || std::find(named.begin(), named.end(), kind) == named.end()) continue;
        call(slot, "event", [&] { slot.module->event(about, kind, bytes, from, time); });
    }
}

void Modules::peer_joined(rep::PeerId id) {
    for_session("peer_joined", [&](Module& m) { m.peer_joined(id); });
}
void Modules::peer_left(rep::PeerId id) {
    for_session("peer_left", [&](Module& m) { m.peer_left(id); });
}
void Modules::peer_silent(rep::PeerId id, bool silent) {
    for_session("peer_silent", [&](Module& m) { m.peer_silent(id, silent); });
}

bool Modules::approve(rep::PeerId who, std::span<rep::Entity* const> group, Bytes args) {
    for (Slot& slot : slots_) {
        if (!slot.session || !names(slot, group)) continue;
        bool yes = true;
        const bool answered = call(slot, "approve", [&] { yes = slot.module->approve(who, group, args); });
        // A feature that fails has no say, as if it were not there.
        if (!answered && !COOP_MUT("no_answer_is_a_no")) continue;
        if (!answered || !yes) return false;
    }
    return true;
}

float Modules::priority(const rep::Entity& e, rep::PeerId receiver) {
    float weight = 1;
    for (Slot& slot : slots_) {
        if (!slot.session || !(slot.kinds >> (e.kind & 63) & 1)) continue;
        float w = 1;
        guard(slot.module->feature, "priority", [&] { w = slot.module->priority(e, receiver); });
        if (std::isfinite(w) && w >= 0) weight *= w;
    }
    return weight;
}

}  // namespace coop::mod
