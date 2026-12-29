// What one machine keeps about its entities. Features see the base class of Record only.
#pragma once

#include <array>
#include <bit>
#include <memory>
#include <vector>

#include "base/mutation.hpp"
#include "rep/replicator.hpp"

namespace coop::rep {

/// State values by field. Keeps its memory when it is emptied.
class Fields {
public:
    struct Field {
        FieldId id = 0;
        u16 waiting = 0;  // local layer only: own changes of it that the host has not answered
        std::vector<u8> value;
    };

    const Field* find(FieldId id) const;
    Field* find(FieldId id) { return const_cast<Field*>(std::as_const(*this).find(id)); }
    Field& put(FieldId id, Bytes value);
    void drop(Field& field);
    void clear() { used_ = 0; }
    std::span<const Field> all() const { return {fields_.data(), used_}; }

private:
    std::vector<Field> fields_;
    size_t used_ = 0;
};

/// One bit per slot of a stream set.
struct Mask {
    u64 word[kMaxStreamFields / 64] = {};

    void set(int i) { word[i / 64] |= u64(1) << (i % 64); }
    bool test(int i) const { return word[i / 64] >> (i % 64) & 1; }
    bool any() const { return (word[0] | word[1]) != 0; }
    void add(const Mask& m) { word[0] |= m.word[0], word[1] |= m.word[1]; }
    void remove(const Mask& m) { word[0] &= ~m.word[0], word[1] &= ~m.word[1]; }
    /// f(int slot), beginning at `from` and going round.
    template <class F>
    void each(int from, F&& f) const {
        for (int part = 0; part < 2; part++)
            for (int w = 0; w < 2; w++)
                for (u64 left = word[w]; left; left &= left - 1) {
                    const int i = w * 64 + std::countr_zero(left);
                    if ((i >= from) == (part == 0) && !f(i)) return;
                }
    }
};

struct StreamValue {
    FieldId field;
    double time;
    Bytes value;
};

/// The streamed fields of one entity. A field keeps its slot.
class StreamSet {
public:
    struct Slot {
        double time = 0;
        u32 frame = 0;  // that brought it, from the present sender; 0: none did
        u32 at = 0;
        FieldId field = 0;
        u8 size = 0, room = 0;
    };

    int count() const { return int(slots_.size()); }
    const Slot& slot(int i) const { return slots_[size_t(i)]; }
    Bytes value(int i) const { return {bytes_.data() + slot(i).at, slot(i).size}; }
    size_t bytes() const { return used_; }
    size_t bytes_waiting(PeerId to) const;
    /// The slots with a value.
    Mask set() const;
    /// -1: not there.
    int find(FieldId field) const;
    /// -1: there is no room for another field.
    int find_or_add(FieldId field);
    /// False when it holds this value of this time already.
    bool store(int i, Bytes value, double time, u32 frame);
    /// Takes over the values of the host, all of them, except where this machine has written something
    /// itself. Returns the slots that have changed.
    Mask take(std::span<const StreamValue> values);
    /// Another ownership begins. The values stay.
    void renew(u32 new_life);
    /// The next frames come from somebody else, with numbers of their own.
    void other_sender();
    void copy(const StreamSet& from, u32 new_life);
    void clear();

    u32 life = 0;            // no two sets, and no two ownerships in one set, have the same
    Mask dirty[kMaxPeers];   // to be sent to that peer
    Mask written;            // by this machine as the owner

private:
    std::vector<Slot> slots_;
    std::vector<u8> bytes_;
    size_t used_ = 0;
    mutable int next_ = 0;  // where the next search begins: fields come in the same order every time
};

/// What a client has done to an entity and has not heard back about.
struct Local {
    Fields fields;           // newest own values; an empty one hides the confirmed value
    PeerId owner = kNoPeer;  // that we expect, while owner_requests > 0
    int owner_requests = 0;  // under way: claims, and after them perhaps a gift
    int claims = 0;
    bool hidden = false;     // our despawn is under way
    StreamSet ahead;         // while claims > 0: the values as we see and write them

    bool idle() const { return fields.all().empty() && owner_requests == 0 && !hidden; }
};

struct Record final : Entity {
    // Confirmed layer: what the host says. Entity::owner and Entity::claiming are what can be read.
    std::vector<u8> info_bytes;
    Fields fields;
    StreamSet base;
    PeerId confirmed_owner = kNoPeer;

    std::unique_ptr<Local> local;
    bool ended = false;   // not in the registry any more, only still readable
    bool queued = false;  // in the list of those with something to send
    bool stale = false;   // while a snapshot is read: not found in it yet

    // Host: when a request or a frame of a peer counts.
    OpNumber surprise[kMaxPeers] = {};
    u32 by_request = 0;   // the owner's own request that made him the owner; 0: it was somebody else's doing

    // Sending, per receiver.
    double sent_at[kMaxPeers] = {};
    u8 resume[kMaxPeers] = {};  // slot to go on with when not everything fitted

    bool hidden() const { return local && local->hidden; }
    /// We have given it away and have no answer yet.
    bool giving() const { return local && local->owner_requests > local->claims; }
    StreamSet& shown() { return local && local->claims > 0 ? local->ahead : base; }
    const StreamSet& shown() const { return const_cast<Record*>(this)->shown(); }
    /// Brings `owner` and `claiming` in line with both layers.
    void refresh(PeerId self);
};

/// All entities of a world. Records are used again; what was removed stays readable until recycle().
class Registry {
public:
    Record* find(EntityId id) const {
        const auto& table = tables_[creator_of(id)];
        return counter_of(id) < table.size() ? table[counter_of(id)] : nullptr;
    }
    Record& add(EntityId id, Kind kind);
    void remove(Record& r);
    void clear();
    void recycle();
    size_t size() const { return size_; }

    /// f(Record&). Records can be added and removed meanwhile.
    template <class F>
    void each(Kind kind, F&& f) {
        visiting_++;
        auto& list = kinds_[kind];
        const bool meets_new_ones = COOP_MUT("a_walk_meets_what_it_makes");
        const size_t there = list.size();  // whoever makes one for each that he sees comes to an end
        for (size_t i = 0; i < (meets_new_ones ? list.size() : there); i++)
            if (list[i]) f(*list[i]);
        if (--visiting_ == 0 && holes_) close_holes();
    }
    template <class F>
    void each(F&& f) {
        for (int kind = 0; kind < 256; kind++) each(Kind(kind), f);
    }

    Local& local(Record& r);
    void drop_local(Record& r);

private:
    void close_holes();

    std::vector<Record*> tables_[kMaxPeers];  // by counter
    std::array<std::vector<Record*>, 256> kinds_;
    size_t size_ = 0;
    int visiting_ = 0;
    bool holes_ = false;
    std::vector<std::unique_ptr<Record>> all_;
    std::vector<Record*> free_, removed_;
    std::vector<std::unique_ptr<Local>> free_locals_;
};

}  // namespace coop::rep
