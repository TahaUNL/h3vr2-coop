#include "game/run/run_state.hpp"

#include <cmath>

#include "base/bytes.hpp"
#include "rep/replicator.hpp"

namespace coop::run {

namespace {

constexpr size_t kMaxStage = 64;

void put(Writer& w, const Exit& exit) {
    w.u8(exit.to_hub);
    w.varint(u64(exit.stage.biome));
    w.varint(u64(exit.stage.stage));
}

Exit get_exit(Reader& r) {
    Exit exit;
    exit.to_hub = r.u8() != 0;
    exit.stage.biome = i32(r.count(kMaxStage));
    exit.stage.stage = i32(r.count(kMaxStage));
    return exit;
}

void put(Writer& w, const Slowdown& slow) {
    w.f32(slow.speed);
    w.f32(slow.duration);
    w.f32(slow.ease_in);
    w.f32(slow.ease_out);
}

Slowdown get_slowdown(Reader& r) {
    Slowdown slow;
    slow.speed = r.f32();
    slow.duration = r.f32();
    slow.ease_in = r.f32();
    slow.ease_out = r.f32();
    if (!sensible(slow)) r.fail();
    return slow;
}

rep::PeerId get_peer(Reader& r) {
    const u8 peer = r.u8();
    if (peer >= rep::kMaxPeers) r.fail();
    return peer;
}

void put(Writer& w, const Pose& pose) {
    w.f32(pose.p.x);
    w.f32(pose.p.y);
    w.f32(pose.p.z);
    w.quat48(pose.q);
}

Pose get_pose(Reader& r) {
    Pose pose;
    pose.p.x = r.f32();
    pose.p.y = r.f32();
    pose.p.z = r.f32();
    pose.q = r.quat48();
    if (!finite(pose)) r.fail();
    return pose;
}

double get_time(Reader& r) {
    const double time = r.f64();
    if (!std::isfinite(time)) r.fail();
    return time;
}

template <class T>
std::optional<T> checked(const Reader& r, const T& value) {
    if (!r.done()) return std::nullopt;
    return value;
}

}  // namespace

bool sensible(const Slowdown& slow) {
    return slow.speed >= 0.01f && slow.speed <= 1 && slow.duration > 0 && slow.duration <= 60 && slow.ease_in >= 0 &&
           slow.ease_in <= slow.duration && slow.ease_out >= 0 && slow.ease_out <= slow.duration;
}

void encode(const PhaseState& state, std::vector<u8>& out) {
    Writer w(out);
    w.u8(u8(state.phase));
    w.bools(state.lost, state.leaving);
    if (state.leaving) w.zigzag(state.day);
}

std::optional<PhaseState> decode_phase(Bytes bytes) {
    Reader r(bytes);
    PhaseState state;
    state.phase = r.enumeration(Phase::Over);
    r.bools(state.lost, state.leaving);
    if (state.leaving) {
        const i64 day = r.zigzag();
        if (day != kNoDay && !is_day(day)) r.fail();
        else state.day = i32(day);
    }
    return checked(r, state);
}

void encode(const CountdownState& state, std::vector<u8>& out) {
    Writer w(out);
    put(w, state.exit);
    w.u8(state.who);
    w.f64(state.ends);
}

std::optional<CountdownState> decode_countdown(Bytes bytes) {
    Reader r(bytes);
    CountdownState state;
    state.exit = get_exit(r);
    state.who = get_peer(r);
    state.ends = get_time(r);
    return checked(r, state);
}

void encode(const Slowdowns& list, std::vector<u8>& out) {
    Writer w(out);
    w.varint(list.count);
    for (const Slowdown& slow : list) {
        w.varint(slow.number);
        put(w, slow);
        w.f64(slow.start);
    }
}

std::optional<Slowdowns> decode_slowdowns(Bytes bytes) {
    Reader r(bytes);
    Slowdowns list;
    const size_t count = r.count(list.items.size());
    for (size_t i = 0; i < count && r.ok(); i++) {
        const u32 number = u32(r.varint());
        Slowdown slow = get_slowdown(r);
        slow.number = number;
        slow.start = get_time(r);
        list.add(slow);
    }
    return checked(r, list);
}

void encode(const Places& list, std::vector<u8>& out) {
    Writer w(out);
    w.varint(list.count);
    for (const Place& place : list) {
        w.u8(place.peer);
        w.u8(place.shared);
        put(w, place.exit);
        if (!place.shared) continue;
        w.f64(place.from);
        put(w, place.back);
    }
}

std::optional<Places> decode_places(Bytes bytes) {
    Reader r(bytes);
    Places list;
    const size_t count = r.count(list.items.size());
    for (size_t i = 0; i < count && r.ok(); i++) {
        Place place;
        place.peer = get_peer(r);
        place.shared = r.u8() != 0;
        place.exit = get_pose(r);
        if (place.shared) {
            place.from = get_time(r);
            place.back = get_pose(r);
        }
        list.add(place);
    }
    return checked(r, list);
}

void encode(const Difficulty& difficulty, std::vector<u8>& out) {
    Writer w(out);
    w.zigzag(difficulty.player_damage);
    w.zigzag(difficulty.enemy_damage);
    w.zigzag(difficulty.powerup_duration);
}

std::optional<Difficulty> decode_difficulty(Bytes bytes) {
    Reader r(bytes);
    Difficulty difficulty;
    difficulty.player_damage = i32(r.zigzag());
    difficulty.enemy_damage = i32(r.zigzag());
    difficulty.powerup_duration = i32(r.zigzag());
    return checked(r, difficulty);
}

void encode(const Rules& rules, std::vector<u8>& out) {
    Writer w(out);
    w.bools(rules.friendly_fire);
    w.u8(u8(rules.respawns));
    w.u8(u8(rules.respawns_here));
}

std::optional<Rules> decode_rules(Bytes bytes) {
    Reader r(bytes);
    Rules rules;
    r.bools(rules.friendly_fire);
    rules.respawns = r.enumeration(Respawns::Relaxed);
    rules.respawns_here = r.enumeration(Respawns::Relaxed);
    return checked(r, rules);
}

void encode(const FreedRuns& freed, std::vector<u8>& out) {
    Writer w(out);
    write(w, freed);
}

std::optional<FreedRuns> decode_freed(Bytes bytes) {
    Reader r(bytes);
    const FreedRuns freed = read_freed(r);
    return checked(r, freed);
}

std::optional<Rules> rules_of(rep::Replicator& registry) {
    std::optional<Rules> rules;
    registry.each(game::kRun, [&](rep::Entity& run) { rules = decode_rules(run.state(game::run_state::kRules)); });
    return rules;
}

std::optional<Difficulty> difficulty_of(rep::Replicator& registry) {
    std::optional<Difficulty> difficulty;
    registry.each(game::kRun, [&](rep::Entity& run) { difficulty = decode_difficulty(run.state(game::run_state::kDifficulty)); });
    return difficulty;
}

std::optional<FreedRuns> freed_of(rep::Replicator& registry) {
    std::optional<FreedRuns> freed;
    registry.each(game::kRun, [&](rep::Entity& run) { freed = decode_freed(run.state(game::run_state::kFreed)); });
    return freed;
}

void encode(const Exit& exit, std::vector<u8>& out) {
    Writer w(out);
    put(w, exit);
}

std::optional<Exit> decode_exit(Bytes bytes) {
    Reader r(bytes);
    const Exit exit = get_exit(r);
    return checked(r, exit);
}

void encode(const Slowdown& slow, std::vector<u8>& out) {
    Writer w(out);
    put(w, slow);
}

std::optional<Slowdown> decode_slow_ask(Bytes bytes) {
    Reader r(bytes);
    const Slowdown slow = get_slowdown(r);
    return checked(r, slow);
}

}  // namespace coop::run
