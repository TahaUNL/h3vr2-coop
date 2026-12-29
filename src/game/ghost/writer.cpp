#include "game/ghost/writer.hpp"

#include <algorithm>
#include <cmath>

#include "base/hash.hpp"
#include "base/mutation.hpp"

namespace coop::ghost {

namespace {

constexpr double kLateValues = 3;  // seconds in which they are looked for in every call

float turned(Quat a, Quat b) { return a == b ? 0 : length(rotation_vector(inverse(a) * b)); }

bool scaled(float a, float b, float prefab, float ratio) {
    const float unit = std::fabs(prefab) > 1e-6f ? std::fabs(prefab) : 1;
    return std::fabs(a - b) > ratio * unit;
}

bool same_bytes(Bytes a, const std::vector<u8>& b) { return std::equal(a.begin(), a.end(), b.begin(), b.end()); }

DeadZone half(const DeadZone& z) { return {z.metres / 2, z.radians / 2, z.ratio / 2, z.blend / 2}; }

/// The first poses of both are the same.
bool same_beginning(const SeatTable& a, const SeatTable& b) {
    for (size_t i = 0; i < std::min(a.size(), b.size()); i++)
        if (differs(a[i], b[i], kStill)) return false;
    return true;
}

}  // namespace

bool differs(const Pose& a, const Pose& b, const DeadZone& z) {
    return distance_sq(a.p, b.p) > z.metres * z.metres || turned(a.q, b.q) > z.radians;
}

bool differs(const PartState& a, const PartState& b, Vec3 prefab_scale, const DeadZone& z) {
    const auto other = [](u16 x, u16 y) { return x != y && x != kUnknown && y != kUnknown; };
    if (a.visible != b.visible) return true;
    if (!a.visible) return false;
    return other(a.mesh, b.mesh) || other(a.material, b.material) || differs(a.pose, b.pose, z) ||
           scaled(a.scale.x, b.scale.x, prefab_scale.x, z.ratio) || scaled(a.scale.y, b.scale.y, prefab_scale.y, z.ratio) ||
           scaled(a.scale.z, b.scale.z, prefab_scale.z, z.ratio) || std::fabs(a.blend - b.blend) > z.blend;
}

FieldWriter::FieldWriter(const Template& t) : template_(t) {}

void FieldWriter::begin(double time, FieldPort& port) {
    parts_.assign(template_.parts.size(), {});
    rounds_ = {};
    take_over(port, true);
    looks_left_ = kLooksAtOnce;
    counted_at_ = time;
    begin_look(port);
    begun_ = true;
    began_ = time;
    calls_ = 0;
}

/// A new owner finds the values of the last one here and goes on from them: what is different now has to be said, also
/// when it is at rest. His very last values can arrive after we have begun, for fields that we have not written yet.
void FieldWriter::take_over(FieldPort& port, bool all) {
    if (COOP_MUT("writer_trusts_nothing_is_there") || (!all && COOP_MUT("late_values_are_not_noticed"))) return;
    const auto changed = [&](Sent& sent, rep::FieldId field, Bytes& value) {
        if (sent.ours) return false;
        value = port.stream(field);
        const u64 hash = value.empty() ? 0 : hash64(value);
        if (!all && hash == sent.value) return false;
        sent = {.there = !value.empty(), .value = hash, .time = -kSwingInterval};
        return true;
    };
    Bytes value;
    for (size_t i = 0; i < parts_.size(); i++) {
        SentPart& sent = parts_[i];
        if (!changed(sent, rep::FieldId(kPart + i), value)) continue;
        PartChange change;
        if (sent.there) sent.unclear = !read_part(value, change);
        sent.state = apply(template_.parts[i], change);
        sent.rest = !change.away;
    }
    for (size_t i = 0; i < rounds_.size(); i++) {
        SentRound& sent = rounds_[i];
        if (!changed(sent, rep::FieldId(kRound + i), value)) continue;
        sent.state = {};
        if (sent.there) sent.unclear = !read_round(value, sent.state);
    }
}

void FieldWriter::begin_look(FieldPort& port) {
    const Bytes look = port.state(kLook), seats = port.state(kSeats);
    has_look_ = !look.empty() && read_look(look, look_);
    if (!has_look_) look_.number = look.empty() ? 0 : look[0];
    own_number_ = false;
    if (seats.empty() || !read_seats(seats, plan_)) {
        plan_ = {};
        plan_.generation = seats.empty() ? 0 : u8(seats[0] + 1);
    }
    plan_.mounts.resize(template_.stacks.size());
    plan_changed_ = false;
    seats_.clear();
    tables_.assign(template_.stacks.size(), 0);
    look_bytes_.assign(look.begin(), look.end());
    seat_bytes_.assign(seats.begin(), seats.end());
}

int FieldWriter::write(const GhostState& now, double time, FieldPort& port) {
    if (!begun_) {
        begin(time, port);
        for (size_t i = 0; i < rounds_.size(); i++) rounds_[i].counted = now.rounds[i].thrown.count;
    }
    else if (time - began_ < kLateValues || calls_ % 36 == 0) take_over(port, false);
    calls_++;
    int written = 0;
    for (size_t i = 0; i < std::min(parts_.size(), now.parts.size()); i++)
        if (followed(template_.parts[i].kind)) written += write_part(i, now.parts[i], time, port);
    for (size_t i = 0; i < rounds_.size(); i++) written += write_round(i, now.rounds[i], time, port);
    written += write_look(now, time, port);
    return written + write_meta(time, port);
}

void FieldWriter::stop(double time, FieldPort& port) {
    if (begun_) {
        bytes_.clear();
        Writer w(bytes_);
        ghost::write_meta({}, w);
        port.set_stream(kMeta, bytes_, time);
    }
    begun_ = false;
}

int FieldWriter::write_part(size_t i, PartState now, double time, FieldPort& port) {
    const Part& part = template_.parts[i];
    SentPart& sent = parts_[i];
    if (now.mesh == kUnknown) now.mesh = sent.state.mesh;
    if (now.material == kUnknown) now.material = sent.state.material;
    const DeadZone& zone = part.dangling ? kSwinging : kStill;
    const bool changed = sent.unclear || differs(now, sent.state, part.rest_scale, zone);
    // What comes near its place in the prefab is there exactly. Two borders, so that something that trembles at one of
    // them does not go back and forth.
    const bool rest = !differs(now, rest_of(part), part.rest_scale, changed ? zone : half(zone)) && !COOP_MUT("never_quite_at_rest");
    if (!changed && (!rest || sent.rest)) {
        if (COOP_MUT("dead_zone_against_last_tick")) sent.state = now;
        return 0;
    }
    // The time of the session can go back: the host's clock has stood still.
    const bool lately = time - sent.time < kSwingInterval - rep::kNetworkTick / 2 && (time >= sent.time || COOP_MUT("swings_when_the_time_comes"));
    if (part.dangling && lately && !COOP_MUT("swinging_parts_in_every_tick")) return 0;

    bytes_.clear();
    Writer w(bytes_);
    if (rest) write_rest(w);
    else ghost::write_part(part, now, w);
    if (!port.set_stream(rep::FieldId(kPart + i), bytes_, time)) return 0;
    PartChange change;
    read_part(bytes_, change);
    sent.state = apply(part, change);
    sent.rest = rest;
    sent.there = sent.ours = true;
    sent.unclear = false;
    sent.time = time;
    return 1;
}

int FieldWriter::write_round(size_t i, const RoundState& now, double time, FieldPort& port) {
    SentRound& sent = rounds_[i];
    const int thrown = thrown_since(sent.counted, now.thrown.count);
    const bool same = now.type == sent.state.type && (now.type == kNoItem || (now.fired == sent.state.fired && !differs(now.pose, sent.state.pose, kStill)));
    if (same && thrown == 0 && !sent.unclear) return 0;
    RoundState told = now;
    told.thrown = sent.state.thrown;
    if (thrown > 0) told.thrown = {COOP_MUT("counts_anew") ? now.thrown.count : thrown_more(told.thrown.count, thrown), now.thrown.type, now.thrown.from};
    bytes_.clear();
    Writer w(bytes_);
    ghost::write_round(told, w);
    if (!port.set_stream(rep::FieldId(kRound + i), bytes_, time)) return 0;
    read_round(bytes_, sent.state);
    sent.counted = now.thrown.count;
    sent.there = sent.ours = true;
    sent.unclear = false;
    return 1;
}

void FieldWriter::choose_tables(const std::vector<Seats>& seats) {
    for (size_t s = 0; s < tables_.size(); s++) {
        const SeatTable& poses = seats[s].poses;
        if (differs(plan_.mounts[s], seats[s].mount, kStill)) {
            plan_.mounts[s] = seats[s].mount;
            plan_changed_ = true;
        }
        if (poses.empty()) continue;
        size_t fits = plan_.tables.size(), shorter = fits;
        for (size_t t = 0; t < plan_.tables.size() && fits == plan_.tables.size(); t++) {
            if (!same_beginning(plan_.tables[t], poses)) continue;
            (plan_.tables[t].size() >= poses.size() ? fits : shorter) = t;
        }
        if (fits == plan_.tables.size()) {
            plan_changed_ = true;
            fits = shorter;
            if (shorter == plan_.tables.size()) {
                if (plan_.tables.size() == kMostTables && !COOP_MUT("tables_without_end")) {
                    // Begin again, with a new generation: looks that are still on their way mean the old numbers.
                    plan_.tables.clear();
                    plan_.generation++;
                    return choose_tables(seats);
                }
                plan_.tables.emplace_back();
            }
            plan_.tables[fits] = poses;
        }
        tables_[s] = u8(fits);
    }
}

int FieldWriter::write_look(const GhostState& now, double time, FieldPort& port) {
    // The last owner's last word can arrive after we have begun.
    if ((!same_bytes(port.state(kLook), look_bytes_) || !same_bytes(port.state(kSeats), seat_bytes_)) && !COOP_MUT("writer_trusts_its_own_look"))
        begin_look(port);

    if (!has_look_ && now.look.plain()) return 0;
    if (now.seats != seats_) {
        choose_tables(now.seats);
        seats_ = now.seats;
    }
    if (has_look_ && now.look == look_.state && !plan_changed_ && tables_ == look_.tables && plan_.generation == look_.generation) return 0;
    looks_left_ = std::min(looks_left_ + std::max(time - counted_at_, 0.0) * kLooksPerSecond, kLooksAtOnce);
    counted_at_ = time;
    if (looks_left_ < 1) return 0;

    next_.number = own_number_ ? look_.number : u8(look_.number == 255 ? 1 : look_.number + 1);
    next_.generation = plan_.generation;
    next_.time = look_time(time);
    next_.state = now.look;
    next_.tables = tables_;
    bytes_.clear();
    Writer w(bytes_);
    ghost::write_look(next_, w);
    rep::FieldValue fields[2] = {{kLook, bytes_}, {}};
    size_t count = 1;
    // The first look brings its seats along in any case: the last owner's last word could still change them.
    const bool with_seats = plan_changed_ || (!own_number_ && !template_.stacks.empty()) || COOP_MUT("seats_with_every_look");
    if (with_seats) {
        more_bytes_.clear();
        Writer m(more_bytes_);
        write_seats(plan_, m);
        fields[count++] = {kSeats, more_bytes_};
    }
    if (!port.set_state({fields, count})) return 0;
    std::swap(look_, next_);
    look_bytes_ = bytes_;
    if (with_seats) seat_bytes_ = more_bytes_;
    has_look_ = own_number_ = true;
    looks_left_ -= 1;
    plan_changed_ = false;
    return int(count);
}

int FieldWriter::write_meta(double time, FieldPort& port) {
    Meta meta;
    meta.live = true;
    meta.look = has_look_ ? look_.number : 0;
    for (size_t i = 0; i < parts_.size(); i++) meta.parts.set(i, parts_[i].there);
    for (size_t i = 0; i < rounds_.size(); i++) meta.rounds.set(i, rounds_[i].there);
    bytes_.clear();
    Writer w(bytes_);
    ghost::write_meta(meta, w);
    // Compared with the registry in every call. Without that, a last "I have stopped" of the last owner could stay for
    // good: what is the same as before does not count as written.
    if (same_bytes(port.stream(kMeta), bytes_)) return 0;
    return port.set_stream(kMeta, bytes_, time);
}

}  // namespace coop::ghost
