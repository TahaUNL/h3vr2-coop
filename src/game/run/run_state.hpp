// What the run entity and the run events carry (schema.hpp: run_state, kExitAsk, kSlowAsk). The alarm on the
// same entity belongs to the world feature.
#pragma once

#include <array>
#include <optional>
#include <vector>

#include "base/math.hpp"
#include "game/run/daily.hpp"
#include "game/run/people.hpp"
#include "game/run/run.hpp"
#include "game/schema.hpp"
#include "rep/types.hpp"

namespace coop::rep {
class Replicator;
}

namespace coop::run {

/// There is one per world, made by the host. What the targets of a scene look like is written on it too (ranges), so
/// there can be some seventy fields. The longest is what was uploaded in this game (world).
inline constexpr rep::KindRules kRunRules{.kind = game::kRun, .name = "run", .max_info = 0, .max_state = 2048};

struct PhaseState {
    Phase phase = Phase::None;
    /// Over because nobody was left alive.
    bool lost = false;
    /// The host is on his way out of this scene; the next world opens in a moment.
    bool leaving = false;
    i32 day = kNoDay;  // … into this daily run
    friend bool operator==(const PhaseState&, const PhaseState&) = default;
};

struct CountdownState {
    Exit exit;
    rep::PeerId who = rep::kNoPeer;
    double ends = 0;  // host time
    friend bool operator==(const CountdownState&, const CountdownState&) = default;
};

/// One slow motion, in seconds of real time.
struct Slowdown {
    u32 number = 0;  // counts in this world, from 1
    float speed = 1, duration = 0, ease_in = 0, ease_out = 0;
    double start = 0;  // host time
    friend bool operator==(const Slowdown&, const Slowdown&) = default;
};

/// Where a player comes out of a tube.
struct Place {
    rep::PeerId peer = rep::kNoPeer;
    Pose exit;  // of his tube
    /// There is no room for a tube of his own. He comes out of the host's, after him, and stands at `back` then and whenever
    /// he comes back.
    bool shared = false;
    double from = 0;  // shared: host time, not before
    Pose back;        // shared: where his feet stand
    friend bool operator==(const Place&, const Place&) = default;
};

using Slowdowns = Few<Slowdown, 8>;
using Places = Few<Place, size_t(rep::kMaxPeers)>;

// Each appends to `out`; reading gives nothing when the bytes make no sense.
void encode(const PhaseState&, std::vector<u8>& out);
void encode(const CountdownState&, std::vector<u8>& out);
void encode(const Slowdowns&, std::vector<u8>& out);
void encode(const Places&, std::vector<u8>& out);
void encode(const Difficulty&, std::vector<u8>& out);
void encode(const Rules&, std::vector<u8>& out);
void encode(const FreedRuns&, std::vector<u8>& out);
void encode(const Exit&, std::vector<u8>& out);     // kExitAsk
void encode(const Slowdown&, std::vector<u8>& out);  // kSlowAsk; number and start are not in it

std::optional<PhaseState> decode_phase(Bytes);
std::optional<CountdownState> decode_countdown(Bytes);
std::optional<Slowdowns> decode_slowdowns(Bytes);
std::optional<Places> decode_places(Bytes);
std::optional<Difficulty> decode_difficulty(Bytes);
std::optional<Rules> decode_rules(Bytes);
std::optional<FreedRuns> decode_freed(Bytes);
std::optional<Exit> decode_exit(Bytes);
std::optional<Slowdown> decode_slow_ask(Bytes);

/// As they stand on the run of the world. Nothing: this machine is not in it.
std::optional<Rules> rules_of(rep::Replicator&);
std::optional<Difficulty> difficulty_of(rep::Replicator&);
std::optional<FreedRuns> freed_of(rep::Replicator&);

/// Numbers that the game can work with: finite, a speed between 0.01 and 1, not longer than a minute.
bool sensible(const Slowdown&);

}  // namespace coop::run
