// The words of the replication layer. What they mean together: docs/REP-LAYER.md.
#pragma once

#include <span>

#include "base/types.hpp"

namespace coop::rep {

using PeerId = u8;
inline constexpr PeerId kHost = 0;
inline constexpr PeerId kNoPeer = 0xFF;
inline constexpr int kMaxPeers = 4;

enum class PeerPhase : u8 {
    Absent,
    Joining,  // connected; the host has not opened a world yet
    Loading,  // knows the world, its scene does not stand yet
    InWorld,
};

/// Raised by the host for every scene it enters. 0: none yet.
using WorldId = u16;

/// Number of an operation. The host counts its decisions through the whole session: 1, 2, 3 …
using OpNumber = u32;
/// The operation that made the owner the owner. Rises with every change of owner.
using Epoch = OpNumber;

/// Names an entity and is never used twice in a session. The creator is in the lowest two bits, his
/// counter above, so that ids are short on the wire.
using EntityId = u32;
inline constexpr EntityId kNoEntity = 0;
inline constexpr u32 kMaxEntityCounter = (1u << 22) - 1;
constexpr EntityId make_entity_id(PeerId creator, u32 counter) { return counter << 2 | creator; }
constexpr PeerId creator_of(EntityId id) { return PeerId(id & 3); }
constexpr u32 counter_of(EntityId id) { return id >> 2; }

using Kind = u8;       // from 1
using FieldId = u16;  // state fields and stream fields are counted separately
using EventKind = u16;

struct FieldValue {
    FieldId field;
    Bytes value;
};

inline constexpr size_t kMaxInfo = 65535;         // bytes
inline constexpr size_t kMaxStateValue = 65535;   // bytes of one state field
inline constexpr size_t kMaxStateFields = 256;    // per entity
inline constexpr size_t kMaxOperation = 524288;   // bytes of info and state in one call
inline constexpr size_t kMaxStreamValue = 255;    // bytes of one stream field
inline constexpr size_t kMaxStreamFields = 128;   // different ones in the life of an entity
inline constexpr size_t kMaxStreamBytes = 8192;   // of all stream fields of an entity together
inline constexpr size_t kMaxEventBytes = 60000;
inline constexpr size_t kMaxArgs = 1024;          // of a claim or a gift
inline constexpr size_t kMaxGroup = 64;           // entities in one claim or gift
inline constexpr size_t kMaxDescription = 262144;
inline constexpr size_t kMaxEntities = 8192;

/// What may be done with the entities of one kind. Every machine is given the same table.
struct KindRules {
    enum class Orphan : u8 { HostTakes, Despawn };

    Kind kind = 0;
    const char* name = "";
    bool anyone_creates = false;  // false: only the host
    bool claimable = false;
    Orphan when_owner_leaves = Orphan::HostTakes;
    size_t max_info = kMaxInfo;
    size_t max_state = kMaxStateValue;  // of one field
    /// How many a machine may create per second, with bursts of three seconds' worth. 0: no limit.
    /// Counted where they are created, so that a loop gone wild ends there and never reaches the others.
    double spawns_per_second = 0;
};

/// Who is told about an event.
struct Audience {
    enum class To : u8 { Others, Owner, Peer };
    To to = To::Others;
    PeerId peer = kNoPeer;

    /// Everybody in the world except the sender.
    static constexpr Audience others() { return {}; }
    /// Whoever owns the entity at the moment the host passes the event on.
    static constexpr Audience owner() { return {To::Owner, kNoPeer}; }
    static constexpr Audience one(PeerId peer) { return {To::Peer, peer}; }
    static constexpr Audience host() { return one(kHost); }
};

enum class Delivery : u8 {
    Ordered,  // in line with everything else that is reliable
    Loose,    // as soon as it is there, not held up by lost packets; dropped when it is a second late
};

}  // namespace coop::rep
