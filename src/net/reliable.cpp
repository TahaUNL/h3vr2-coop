#include "net/reliable.hpp"

namespace coop::net {

void BlockPool::grow(size_t index) {
    const size_t size = kSizes[index], count = kPerSlab[index];
    slabs_.push_back(std::make_unique<u8[]>(size * count));
    owned_ += size * count;
    for (size_t i = 0; i < count; i++) free_[index].push_back(slabs_.back().get() + i * size);
}

void SendQueue::push(const Unit& unit) {
    if (end_ - first_ == ring_.size()) {
        std::vector<Unit> larger(ring_.size() * 2);
        for (u64 s = first_; s < end_; s++) larger[s & (larger.size() - 1)] = at(s);
        ring_.swap(larger);
    }
    at(end_++) = unit;
}

std::optional<u64> SendQueue::next_to_send() {
    if (lost_ > 0) {
        first_lost_ = std::max(first_lost_, first_);
        while (at(first_lost_).state != Unit::State::Lost) first_lost_++;
        return first_lost_;
    }
    if (next_ < end_ && next_ - first_ < kUnitWindow) return next_;
    return std::nullopt;
}

bool SendQueue::sent(u64 sequence, u64 packet) {
    Unit& unit = at(sequence);
    const bool again = sequence < next_;
    if (again) lost_--;
    else next_++;
    unit.state = Unit::State::Flying;
    unit.packet = packet;
    return again;
}

void SendQueue::lost(u64 sequence, u64 packet) {
    if (sequence < first_ || sequence >= next_) return;
    Unit& unit = at(sequence);
    if (unit.state != Unit::State::Flying || unit.packet != packet) return;
    unit.state = Unit::State::Lost;
    lost_++;
    first_lost_ = std::min(first_lost_, sequence);
}

void SendQueue::repeat_oldest(int count) {
    for (u64 s = first_; s < next_ && count > 0; s++) {
        if (at(s).state == Unit::State::Arrived) continue;
        lost(s, at(s).packet);
        count--;
    }
}

size_t SendQueue::arrived(u64 sequence, BlockPool& pool) {
    if (sequence < first_ || sequence >= next_) return 0;
    Unit& unit = at(sequence);
    if (unit.state == Unit::State::Arrived) return 0;
    if (unit.state == Unit::State::Lost) lost_--;
    const size_t cost = unit.cost();
    pool.give(unit.data, unit.length);
    unit.data = nullptr;
    unit.state = Unit::State::Arrived;
    while (first_ < next_ && at(first_).state == Unit::State::Arrived) first_++;
    return cost;
}

}  // namespace coop::net
