// Which numbered datagrams arrived, on both ends of a connection. The receiver writes
// acknowledgements from ReceivedPackets; the sender keeps in SentPackets what each datagram carried
// until its fate is known.
//
// An acknowledgement: u16 newest | varint ms it waited at most | u8 runs | varint received
//                     then for each further run: varint missing | varint received
// The runs go from the newest number downwards.
#pragma once

#include <array>
#include <vector>

#include "base/bytes.hpp"
#include "base/mutation.hpp"

namespace coop::net {

/// The full number whose low 16 bits are `low` and that is nearest to `near_to`. May be below 1.
inline i64 widen(u16 low, u64 near_to) { return i64(near_to) + i16(u16(low - u16(near_to))); }

class ReceivedPackets {
public:
    /// Numbers further behind the newest are treated as repeats.
    static constexpr u64 kWindow = 1024;
    static constexpr size_t kMaxRuns = 32;

    /// Numbers start at 1; 0 means that nothing has arrived.
    u64 newest() const { return newest_; }
    /// False for a repeat.
    bool add(u64 number);
    void write_ack(Writer& w, u32 waited_ms) const;
    /// The other side has seen an acknowledgement that was written when `newest` was the newest.
    void ack_arrived(u64 newest);

private:
    bool has(u64 n) const { return (bits_[n % kWindow / 64] >> (n % 64)) & 1; }

    std::array<u64, kWindow / 64> bits_{};
    u64 newest_ = 0;
    u64 lowest_to_report_ = 1;
};

/// One reliable unit that a datagram carried.
struct UnitRef {
    u64 sequence;
    u8 queue;
};

struct SentPacket {
    enum class State : u8 {
        None,
        Light,   // nothing in it needs an answer
        Flying,  // counted as in flight until acknowledged or lost
        Lost,
        Arrived,
    };
    u64 number = 0;
    double sent_at = 0;
    u32 size = 0;
    u32 bulk = 0;         // of this: reliable units
    State state = State::None;
    u16 units = 0;
    u16 notice = 0;       // number of the announced silence it carried
    u64 first_unit = 0;
    u64 acknowledged = 0;  // newest number that it acknowledged
};

class SentPackets {
public:
    static constexpr u64 kSize = 1024;

    SentPackets() : packets_(kSize), units_(kUnits) {}

    /// Null when that packet was never sent or is forgotten.
    SentPacket* find(u64 number) {
        SentPacket& p = packets_[number % kSize];
        return p.number == number && p.state != SentPacket::State::None ? &p : nullptr;
    }
    /// The slot for the next packet. Whoever uses it must have settled what is in it.
    SentPacket& slot(u64 number) { return packets_[number % kSize]; }

    u64 units_end() const { return units_end_; }
    void add_unit(UnitRef unit) { units_[units_end_++ % kUnits] = unit; }
    template <class F>
    void each_unit(const SentPacket& p, F&& f) const {
        if (p.first_unit + kUnits < units_end_) return;  // overwritten: nobody knows any more what it carried
        if (COOP_MUT("units_are_orphaned") && p.number % 50 == 0) return;
        for (u64 i = p.first_unit; i < p.first_unit + p.units; i++) f(units_[i % kUnits]);
    }

private:
    static constexpr u64 kUnits = 8192;
    std::vector<SentPacket> packets_;
    std::vector<UnitRef> units_;
    u64 units_end_ = 0;
};

// ---- inline

inline bool ReceivedPackets::add(u64 n) {
    if (n > newest_) {
        const u64 first = n - newest_ > kWindow ? n - kWindow + 1 : newest_ + 1;
        for (u64 i = first; i <= n; i++) bits_[i % kWindow / 64] &= ~(1ull << (i % 64));
        newest_ = n;
    } else if (newest_ - n >= kWindow || has(n)) {
        return false;
    }
    bits_[n % kWindow / 64] |= 1ull << (n % 64);
    if (n < lowest_to_report_) lowest_to_report_ = n;
    return true;
}

inline void ReceivedPackets::write_ack(Writer& w, u32 waited_ms) const {
    struct Run {
        u64 missing, received;
    } runs[kMaxRuns];
    size_t count = 0;
    const u64 lowest = std::max(lowest_to_report_, newest_ >= kWindow ? newest_ - kWindow + 1 : 1);
    for (u64 at = newest_; at >= lowest && count < kMaxRuns;) {
        Run run{};
        for (; at >= lowest && !has(at); at--) run.missing++;
        for (; at >= lowest && has(at); at--) run.received++;
        if (run.received > 0) runs[count++] = run;
    }
    w.u16(u16(newest_));
    w.varint(waited_ms);
    w.u8(u8(count));
    for (size_t i = 0; i < count; i++) {
        if (i > 0) w.varint(runs[i].missing);
        w.varint(runs[i].received);
    }
}

inline void ReceivedPackets::ack_arrived(u64 newest) {
    if (newest >= lowest_to_report_) lowest_to_report_ = newest + 1;
}

}  // namespace coop::net
