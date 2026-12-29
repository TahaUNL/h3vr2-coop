#include "game/ghost/reader.hpp"

#include <algorithm>

#include "base/mutation.hpp"
#include "game/ghost/writer.hpp"

namespace coop::ghost {

namespace {
constexpr size_t kMostWaiting = 8;  // looks
constexpr double kLongAgo = 1;
}  // namespace

void FieldReader::clear() {
    meta_ = {};
    complete_ = write_all_ = false;
    for (auto& track : parts_)
        if (track) track->clear();
    for (auto& track : rounds_)
        if (track) track->clear();
    parts_here_.reset();
    parts_moving_.reset();
    rounds_here_.reset();
    rounds_moving_.reset();
    newest_look_ = 0;
    has_look_ = false;
    waiting_ = 0;
    plan_ = plan_before_ = {};
}

bool FieldReader::take_stream(rep::FieldId field, Bytes value, double time, const Template* known) {
    const auto put = [&](auto& track, const auto& sample, double interval) {
        using T = std::remove_cvref_t<decltype(sample)>;
        if (!track) track = std::make_unique<Track<T>>();
        // A field that is new in a complete look: until now it was as in the prefab.
        if (track->empty() && complete_ && !COOP_MUT("first_value_from_nowhere")) track->push(time - kLongAgo, T{});
        track->push(time, sample, 0, interval);
    };
    if (value.empty()) return false;
    if (field == kMeta) {
        if (Meta meta; read_meta(value, meta)) meta_ = meta;
        else unreadable++;
        if (!meta_.live) complete_ = false;
        check();
        return true;
    }
    if (field >= kRound && field < kRound + kMostRounds) {
        const size_t i = size_t(field - kRound);
        RoundState round;
        if (!read_round(value, round)) unreadable++, round = {};
        put(rounds_[i], round, rep::kNetworkTick);
        rounds_here_.set(i);
        rounds_moving_.set(i);
        check();
        return true;
    }
    if (field >= kPart && field < kPart + kMostParts) {
        const size_t i = size_t(field - kPart);
        PartChange change;
        if (!read_part(value, change)) unreadable++, change = {};
        const bool swings = known && i < known->parts.size() && known->parts[i].dangling;
        put(parts_[i], change, swings ? kSwingInterval : rep::kNetworkTick);
        parts_here_.set(i);
        parts_moving_.set(i);
        check();
        return true;
    }
    return false;
}

bool FieldReader::take_state(rep::FieldId field, Bytes value) {
    if (field == kSeats) {
        SeatPlan plan;
        if (value.empty()) return true;
        if (!read_seats(value, plan)) {
            unreadable++;
            return true;
        }
        if (plan.generation != plan_.generation) plan_before_ = std::move(plan_);
        plan_ = std::move(plan);
        return true;
    }
    if (field != kLook) return false;
    newest_look_ = value.empty() ? 0 : value[0];
    if (!value.empty()) {
        if (waiting_ == kMostWaiting) {
            // Too many at once: the oldest is not shown for its time any more.
            std::rotate(looks_.begin(), looks_.begin() + 1, looks_.begin() + i64(waiting_));
            waiting_--;
        }
        if (looks_.size() == waiting_) looks_.emplace_back();
        if (read_look(value, looks_[waiting_])) waiting_++;
        else unreadable++;
    }
    check();
    return true;
}

void FieldReader::check() {
    if (complete_ || !meta_.live) return;
    if ((meta_.parts & ~parts_here_).any() || (meta_.rounds & ~rounds_here_).any()) {
        if (!COOP_MUT("complete_with_the_first_field")) return;
    }
    if (meta_.look != 0 && meta_.look != newest_look_ && !COOP_MUT("any_look_will_do")) return;
    complete_ = write_all_ = true;
    // Looks that still wait and were written before the owner began have nothing to do with these fields. If he knew of
    // none, there was none: what waits is newer.
    if (meta_.look == 0) return;
    size_t old = 0;
    while (old < waiting_ && looks_[old].number != meta_.look) old++;
    std::rotate(looks_.begin(), looks_.begin() + i64(old), looks_.begin() + i64(waiting_));
    waiting_ -= old;
    has_look_ = has_look_ && look_.number == meta_.look;
}

void FieldReader::show(const rep::Playback& now, const Template& t, GhostState& state, Changes& changes) {
    if (!complete_) return;
    if (write_all_) {
        make_rest(t, state);
        changes.all();
        parts_moving_ = parts_here_;
        rounds_moving_ = rounds_here_;
        if (has_look_ && !COOP_MUT("look_is_forgotten")) apply_look(look_, t, state);
        write_all_ = false;
    }
    if (parts_moving_.any())
        for (size_t i = 0; i < std::min(t.parts.size(), parts_.size()); i++) {
            if (!parts_moving_.test(i)) continue;
            const PartState next = apply(t.parts[i], parts_[i]->at(now));
            if (parts_[i]->settled(now)) parts_moving_.reset(i);
            if (next == state.parts[i]) continue;
            state.parts[i] = next;
            changes.parts.set(i);
        }
    if (rounds_moving_.any())
        for (size_t i = 0; i < rounds_.size(); i++) {
            if (!rounds_moving_.test(i)) continue;
            const RoundState next = rounds_[i]->at(now);
            if (rounds_[i]->settled(now)) rounds_moving_.reset(i);
            if (next == state.rounds[i]) continue;
            state.rounds[i] = next;
            changes.rounds.set(i);
        }
    show_look(now, t, state, changes);
}

void FieldReader::show_look(const rep::Playback& now, const Template& t, GhostState& state, Changes& changes) {
    // Each look has its moment, like the values of the streams: the round leaves the magazine when the bolt takes it.
    // The first one is wanted at once, and all of them as long as nothing has been heard of the owner that would set his
    // clock.
    const bool at_once = now.newest == 0 || COOP_MUT("looks_come_at_once");
    size_t use = 0;
    while (use < waiting_ && ((use == 0 && !has_look_) || at_once || is_due(looks_[use].time, now.time))) use++;
    if (use == 0) return;
    std::swap(look_, looks_[use - 1]);
    apply_look(look_, t, state);
    changes.look = has_look_ = true;
    std::rotate(looks_.begin(), looks_.begin() + i64(use), looks_.begin() + i64(waiting_));
    waiting_ -= use;
}

void FieldReader::apply_look(const Look& look, const Template& t, GhostState& state) {
    state.look = look.state;
    state.look.stacks.resize(t.stacks.size());
    state.seats.resize(t.stacks.size());
    const SeatPlan& plan = look.generation == plan_.generation ? plan_ : plan_before_;
    for (size_t s = 0; s < t.stacks.size(); s++) {
        std::vector<Shell>& shells = state.look.stacks[s].shells;
        Seats& seats = state.seats[s];
        seats.poses.clear();
        if (s < plan.mounts.size()) seats.mount = plan.mounts[s];
        if (shells.empty()) continue;
        const size_t table = s < look.tables.size() ? look.tables[s] : plan.tables.size();
        const size_t known = plan.generation == look.generation && table < plan.tables.size() ? plan.tables[table].size() : 0;
        if (known < shells.size()) without_seats++, shells.resize(known);
        for (size_t i = 0; i < shells.size(); i++) seats.poses.push_back(plan.tables[table][i]);
    }
}

}  // namespace coop::ghost
