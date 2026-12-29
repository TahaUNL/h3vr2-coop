// How things are written into messages. The layout as a whole: docs/REP-LAYER.md, "On the wire".
#pragma once

#include "base/bytes.hpp"
#include "base/mutation.hpp"
#include "rep/record.hpp"

namespace coop::rep::wire {

/// Items of the ordered channel, host → client. The byte also carries the peer who caused it.
enum class Op : u8 {
    // with a number of their own
    Spawn,
    Despawn,
    State,
    Owner,
    Refused,
    Joined,
    Left,
    Entered,   // a snapshot was made for that peer...
    Snapshot,  // ...who gets this instead
    // without
    Part,  // of a snapshot that is too large for one message
    World,
    Event,
    Digest,
    Silent,
    Last = Silent,
};
constexpr bool has_number(Op op) { return op <= Op::Snapshot; }

/// Items of the ordered channel, client → host.
enum class Ask : u8 {
    // counted and answered
    Spawn,
    Despawn,
    State,
    Claim,
    Give,
    // not
    Seen,
    Event,
    Ready,
    Resync,
    Last = Resync,
};

/// Why the host has said no. For the log.
enum class No : u8 { TooLate, NotYours, NotAllowed, NotApproved, ReceiverGone, TooMany, Last = TooMany };
const char* name(No reason);

/// Times are steps of 0.1 ms since the opening of the world.
class Clock {
public:
    double base = 0;
    /// On the host its own time, which is everybody's: nothing has happened later. Who says so has not heard yet that this
    /// clock has stood still together with the machine, and what he says is from now.
    double now = 1e300;
    u32 stamp(double time) const;
    double time(u32 stamp) const {
        const double t = base + stamp * kStep;
        return t > now + (COOP_MUT("nobody_may_be_wrong") ? 0 : kWrong) && !COOP_MUT("things_of_the_future") ? now : t;
    }

private:
    static constexpr double kStep = 1e-4;
    static constexpr double kWrong = 0.5;  // seconds; less than that the others can be wrong about it at any time
};

struct Event {
    PeerId from = kNoPeer;
    Audience audience;
    EntityId about = kNoEntity;
    EventKind kind = 0;
    double time = 0;
    Bytes bytes;
};

// The readers return views into the message and fail when there is more than fits.
void write(Writer& w, std::span<const FieldValue> fields);
std::span<FieldValue> read(Reader& r, std::span<FieldValue> room);
void write(Writer& w, std::span<const EntityId> ids);
std::span<EntityId> read(Reader& r, std::span<EntityId> room);
void write(Writer& w, const Clock& clock, std::span<const StreamValue> values);
std::span<StreamValue> read(Reader& r, const Clock& clock, std::span<StreamValue> room);
void write(Writer& w, const Clock& clock, const Event& e);
Event read_event(Reader& r, const Clock& clock);

/// The id of an entity that is to be added. A wild one would make the registry take gigabytes.
EntityId new_id(Reader& r);

/// A varint that must fit into 32, 16 or 8 bits.
template <class T>
T number(Reader& r) {
    return T(r.count(T(~T(0))));
}

}  // namespace coop::rep::wire
