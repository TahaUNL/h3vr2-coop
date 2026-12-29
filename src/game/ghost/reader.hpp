// The other side: puts the fields together again, in whatever order they come, and says how the item looked at the
// moment that is shown.
#pragma once

#include <array>
#include <bitset>
#include <memory>
#include <vector>

#include "game/ghost/codec.hpp"
#include "game/ghost/state.hpp"
#include "rep/interp.hpp"

namespace coop::ghost {

/// What a call of FieldReader::show() has changed.
struct Changes {
    std::bitset<size_t(kMostParts)> parts;
    std::bitset<size_t(kMostRounds)> rounds;
    bool look = false;  // also the seats

    void all() { parts.set(), rounds.set(), look = true; }
    bool any() const { return look || parts.any() || rounds.any(); }
};

class FieldReader {
public:
    /// Nothing is known any more: another owner, or another registry. All fields there are have to be taken again.
    void clear();
    /// A value that is newer than all before it of this field; the registry sorts that out. `known`: the template if
    /// it is loaded. False: not a field of the look.
    bool take_stream(rep::FieldId field, Bytes value, double time, const Template* known);
    bool take_state(rep::FieldId field, Bytes value);

    /// All fields that the owner has written are here. Stays true when they change; false again when he has stopped
    /// watching the item.
    bool complete() const { return complete_; }

    /// Brings `state` to this moment and adds what has changed. Only while complete(); the first time it writes
    /// everything. `state` is not to be changed by anybody else between two calls.
    void show(const rep::Playback& now, const Template& t, GhostState& state, Changes& changes);

    // Since the start.
    int unreadable = 0;     // values that nobody can read; must stay 0
    int without_seats = 0;  // looks that came before their seats: after a change of owner, for a moment

private:
    static constexpr int kSamples = 12;
    template <class T>
    using Track = rep::Track<T, kSamples>;

    void check();
    void show_look(const rep::Playback& now, const Template& t, GhostState& state, Changes& changes);
    void apply_look(const Look& look, const Template& t, GhostState& state);

    Meta meta_;
    bool complete_ = false;
    bool write_all_ = false;

    std::array<std::unique_ptr<Track<PartChange>>, size_t(kMostParts)> parts_;
    std::array<std::unique_ptr<Track<RoundState>>, size_t(kMostRounds)> rounds_;
    std::bitset<size_t(kMostParts)> parts_here_, parts_moving_;
    std::bitset<size_t(kMostRounds)> rounds_here_, rounds_moving_;

    u8 newest_look_ = 0;       // its number
    std::vector<Look> looks_;  // in the order of their times; the first `waiting_` have not been shown
    size_t waiting_ = 0;
    Look look_;                // the one that is shown
    bool has_look_ = false;
    SeatPlan plan_, plan_before_;
};

}  // namespace coop::ghost
