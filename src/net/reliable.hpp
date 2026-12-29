// Queues behind the two reliable deliveries. A reliable message travels as one unit, or, when it is
// large, as several (fragments) with consecutive sequence numbers. Each delivery counts its units on
// its own. Which datagram carried a unit, and whether it arrived, is the business of packet_log.hpp.
#pragma once

#include <algorithm>
#include <array>
#include <memory>
#include <optional>
#include <vector>

#include "base/mutation.hpp"
#include "net/packet_log.hpp"

namespace coop::net {

/// Units of one queue that may be under way at the same time.
inline constexpr u64 kUnitWindow = 1024;
/// Message bytes in each fragment but the last. Leaves room for an acknowledgement beside it.
inline constexpr size_t kFragmentSize = 1160;

/// Small blocks of memory in three sizes. Blocks that are given back are used again; all of them are
/// freed with the pool.
class BlockPool {
public:
    static constexpr size_t kLargest = 1200;

    u8* take(size_t size) {
        std::vector<u8*>& free = free_[index_of(size)];
        if (free.empty()) grow(index_of(size));
        u8* block = free.back();
        free.pop_back();
        return block;
    }
    void give(u8* block, size_t size) {
        if (block) free_[index_of(size)].push_back(block);
    }
    size_t bytes_owned() const { return owned_; }

private:
    static constexpr size_t kSizes[3] = {64, 256, kLargest};
    static constexpr size_t kPerSlab[3] = {64, 16, 8};
    static size_t index_of(size_t size) { return size <= kSizes[0] ? 0 : size <= kSizes[1] ? 1 : 2; }
    void grow(size_t index);

    std::vector<u8*> free_[3];
    std::vector<std::unique_ptr<u8[]>> slabs_;
    size_t owned_ = 0;
};

struct Unit {
    enum class State : u8 { New, Flying, Lost, Arrived };
    u8* data = nullptr;
    u16 length = 0;
    u16 index = 0, count = 0;  // fragment `index` of `count`; count 0: a whole message
    bool control = false;      // of the session itself, not of the layer above
    State state = State::New;
    u64 packet = 0;            // the last datagram that carried it

    /// What it counts against the limit of a connection.
    size_t cost() const { return length + 48u; }
    Bytes bytes() const { return {data, length}; }
};

/// Units on their way to the other side, oldest first.
class SendQueue {
public:
    bool empty() const { return first_ == end_; }
    /// Units that were accepted and have not arrived.
    u64 waiting() const { return end_ - first_; }
    bool has_flying() const { return next_ - first_ > lost_; }
    Unit& at(u64 sequence) { return ring_[sequence & (ring_.size() - 1)]; }

    void push(const Unit& unit);
    /// The oldest one if it is under way.
    const Unit* oldest_flying() { return first_ < next_ && at(first_).state == Unit::State::Flying ? &at(first_) : nullptr; }
    void oldest_is_lost() { lost(first_, at(first_).packet); }
    /// The unit to send next: lost ones first. Nothing: all is under way, or the window is full.
    std::optional<u64> next_to_send();
    /// True if it had been sent before.
    bool sent(u64 sequence, u64 packet);
    void lost(u64 sequence, u64 packet);
    /// Sends the oldest `count` units again without knowing what became of them.
    void repeat_oldest(int count);
    /// Frees the unit. Returns its cost, 0 if it had arrived before.
    size_t arrived(u64 sequence, BlockPool& pool);

private:
    std::vector<Unit> ring_ = std::vector<Unit>(64);
    u64 first_ = 0;  // the oldest that has not arrived
    u64 next_ = 0;   // the first that was never sent
    u64 end_ = 0;
    u64 lost_ = 0;
    u64 first_lost_ = 0;  // no lost unit is older than this
};

enum class Taken : u8 {
    Yes,
    Repeat,
    Bad,  // no honest sender does this
};

/// Hands reliable ordered messages on in the order in which they were sent.
class OrderedReceiver {
public:
    /// Calls deliver(message, control) for every message that is complete and next; deliver returns
    /// false to stop (the connection was closed from inside).
    template <class Deliver>
    Taken take(u16 sequence, const Unit& unit, Bytes bytes, BlockPool& pool, size_t max_message, Deliver&& deliver);

private:
    template <class Deliver>
    bool next_unit(const Unit& unit, Bytes bytes, size_t max_message, bool& bad, Deliver&& deliver);

    std::vector<Unit> early_ = std::vector<Unit>(kUnitWindow);  // Arrived: waits for the ones before it
    u64 expected_ = 0;
    std::vector<u8> partial_;  // grows with what arrives, never with what is announced
    u16 next_index_ = 0;       // of the message in partial_, 0: none
    u16 count_ = 0;
};

/// Hands reliable unordered messages on as soon as they are complete, each once.
class UnorderedReceiver {
public:
    template <class Deliver>
    Taken take(u16 sequence, const Unit& unit, Bytes bytes, BlockPool& pool, size_t max_message, Deliver&& deliver);

private:
    struct Group {
        u64 first = 0;
        u16 count = 0, received = 0;
        size_t length = 0;
        std::vector<u8*> blocks;
    };
    bool seen(u64 n) const { return (seen_[n % kUnitWindow / 64] >> (n % 64)) & 1; }

    std::array<u64, kUnitWindow / 64> seen_{};
    u64 lowest_missing_ = 0;
    std::vector<Group> groups_, spare_;
    size_t held_ = 0;  // fragments in all groups
    std::vector<u8> whole_;
};

// ---- templates

template <class Deliver>
bool OrderedReceiver::next_unit(const Unit& unit, Bytes bytes, size_t max_message, bool& bad, Deliver&& deliver) {
    if (unit.count == 0) {
        bad = next_index_ != 0;  // in the middle of another message
        return !bad && deliver(bytes, unit.control);
    }
    if (unit.index == 0) {
        partial_.clear();
        count_ = unit.count;
        if (next_index_ != 0) bad = true;
        next_index_ = 0;
    }
    if (unit.index != next_index_ || unit.count != count_ || partial_.size() + bytes.size() > max_message) bad = true;
    if (bad) return false;
    partial_.insert(partial_.end(), bytes.begin(), bytes.end());
    if (++next_index_ < count_) return true;
    next_index_ = 0;
    return deliver(Bytes(partial_), unit.control);
}

template <class Deliver>
Taken OrderedReceiver::take(u16 sequence, const Unit& unit, Bytes bytes, BlockPool& pool, size_t max_message, Deliver&& deliver) {
    const i64 number = widen(sequence, expected_);
    const i64 ahead = number - i64(expected_);
    if (ahead < 0) return Taken::Repeat;
    if (u64(ahead) >= kUnitWindow) return Taken::Bad;
    if (ahead > 0 && !COOP_MUT("ordered_as_it_comes")) {
        Unit& slot = early_[u64(number) % kUnitWindow];
        if (slot.state == Unit::State::Arrived) return Taken::Repeat;
        slot = unit;
        slot.state = Unit::State::Arrived;
        slot.length = u16(bytes.size());
        slot.data = pool.take(bytes.size());
        std::copy(bytes.begin(), bytes.end(), slot.data);
        return Taken::Yes;
    }
    bool bad = false;
    expected_ = u64(number) + 1;
    bool go_on = next_unit(unit, bytes, max_message, bad, deliver);
    while (go_on && early_[expected_ % kUnitWindow].state == Unit::State::Arrived) {
        const Unit next = early_[expected_ % kUnitWindow];
        early_[expected_ % kUnitWindow].state = Unit::State::New;
        expected_++;
        go_on = next_unit(next, next.bytes(), max_message, bad, deliver);
        pool.give(next.data, next.length);
    }
    return bad ? Taken::Bad : Taken::Yes;
}

template <class Deliver>
Taken UnorderedReceiver::take(u16 sequence, const Unit& unit, Bytes bytes, BlockPool& pool, size_t max_message, Deliver&& deliver) {
    const i64 number = widen(sequence, lowest_missing_);
    if (number < i64(lowest_missing_)) return Taken::Repeat;
    const u64 n = u64(number);
    if (n - lowest_missing_ >= kUnitWindow) return Taken::Bad;
    if (seen(n) && !COOP_MUT("unordered_repeats")) return Taken::Repeat;
    seen_[n % kUnitWindow / 64] |= 1ull << (n % 64);
    for (; seen(lowest_missing_); lowest_missing_++) seen_[lowest_missing_ % kUnitWindow / 64] &= ~(1ull << (lowest_missing_ % 64));

    if (unit.count == 0) {
        deliver(bytes, unit.control);
        return Taken::Yes;
    }
    if (n < unit.index) return Taken::Bad;
    const u64 first = n - unit.index;
    auto group = std::find_if(groups_.begin(), groups_.end(), [&](const Group& g) { return g.first == first; });
    if (group == groups_.end()) {
        if (spare_.empty()) spare_.emplace_back();
        groups_.push_back(std::move(spare_.back()));
        spare_.pop_back();
        group = groups_.end() - 1;
        group->first = first;
        group->count = unit.count;
        group->received = 0;
        group->length = 0;
        group->blocks.assign(unit.count, nullptr);
    }
    // An honest sender has at most a window of units under way, so this many can be waiting for the rest
    // of their message: those of the window and the already received parts of two messages at its edges.
    const size_t most = kUnitWindow + 2 * (max_message / kFragmentSize + 1);
    if (group->count != unit.count || group->blocks[unit.index] || (held_ >= most && !COOP_MUT("fragments_without_limit")))
        return Taken::Bad;
    u8* block = pool.take(kFragmentSize);
    std::copy(bytes.begin(), bytes.end(), block);
    group->blocks[unit.index] = block;
    group->length += bytes.size();
    held_++;
    if (++group->received < group->count) return Taken::Yes;

    whole_.clear();
    for (size_t i = 0; i < group->blocks.size(); i++) {
        const size_t length = std::min(kFragmentSize, group->length - whole_.size());
        whole_.insert(whole_.end(), group->blocks[i], group->blocks[i] + length);
        pool.give(group->blocks[i], kFragmentSize);
    }
    held_ -= group->count;
    spare_.push_back(std::move(*group));
    if (group != groups_.end() - 1) *group = std::move(groups_.back());
    groups_.pop_back();
    deliver(Bytes(whole_), unit.control);
    return Taken::Yes;
}

}  // namespace coop::net
