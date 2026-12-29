// The frames between this machine and one other: their numbers, what was in them, which have arrived.
#pragma once

#include <algorithm>
#include <array>
#include <vector>

#include "base/bytes.hpp"
#include "rep/record.hpp"

namespace coop::rep {

/// First in, first out, in memory that is used again.
template <class T>
class Queue {
public:
    size_t size() const { return items_.size() - head_; }
    T& operator[](size_t i) { return items_[head_ + i]; }
    void push(const T& item) {
        if (head_ > 32 && 2 * head_ > items_.size()) {
            items_.erase(items_.begin(), items_.begin() + std::ptrdiff_t(head_));
            head_ = 0;
        }
        items_.push_back(item);
    }
    void pop(size_t count = 1) { head_ += count; }

private:
    std::vector<T> items_;
    size_t head_ = 0;
};

class Lane {
public:
    /// These fields of an entity are in a frame.
    struct Entry {
        EntityId id;
        u32 life;  // of the stream set
        Mask slots;
    };

    // ---- out
    u32 next_number() const { return next_; }
    void sent(std::span<const Entry> entries, double now);
    /// The other side has frame `last` and those before it, except the ones marked in `missing` (lowest bit:
    /// last - 1). A frame is lost when one that was sent a little later has arrived, and there is always a later
    /// one: calls lost(const Entry&) for what was in it.
    template <class F>
    void acknowledged(u32 last, u64 missing, F&& lost) {
        for (size_t i = 0; i < frames_.size() && frames_[i].number <= last; i++) {
            const u32 back = last - frames_[i].number;  // 0: the last one itself
            if (frames_[i].done || (back > 0 && (back > 64 || missing >> (back - 1) & 1))) continue;
            frames_[i].done = true;
            newest_arrived_ = std::max(newest_arrived_, frames_[i].at);
        }
        size_t entry = 0;
        for (size_t i = 0; i < frames_.size(); i++) {
            Frame& f = frames_[i];
            if (!f.done && f.at <= newest_arrived_ - kReorder) {
                f.done = true;
                lost_++;
                for (size_t k = 0; k < f.entries; k++) lost(entries_[entry + k]);
            }
            entry += f.entries;
        }
        while (frames_.size() > 0 && frames_[0].done) {
            entries_.pop(frames_[0].entries);
            frames_.pop();
        }
    }
    u64 lost_so_far() const { return lost_; }

    // ---- in
    /// False when it has been here before, or is so old that nobody knows.
    bool received(u32 number);
    /// The newest one that has arrived.
    u32 last_received() const { return last_; }
    /// The other side has said everything with several frames in a row, and this is the `nth` of them, counted from 0;
    /// `last`: there are no more. True when it was the only one that was still missing.
    bool completes(u32 number, u32 nth, bool last);
    /// The two numbers that acknowledged() takes on the other side.
    void write_ack(Writer& w) const {
        w.varint(last_);
        w.varint(missing_);
    }

private:
    static constexpr double kReorder = 0.025;  // seconds

    struct Frame {
        double at;
        u32 number;
        u32 entries;
        bool done;  // has arrived or is lost
    };

    u32 next_ = 1;
    Queue<Frame> frames_;
    Queue<Entry> entries_;
    double newest_arrived_ = -1e9;  // when it was sent
    u64 lost_ = 0;

    u32 last_ = 0;
    u64 missing_ = 0;
    struct Row {
        u32 first = 0, arrived = 0, all = 0;  // all: 0 until the last one is here
    };
    std::array<Row, 8> rows_;
};

}  // namespace coop::rep
