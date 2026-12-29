#include "rep/lane.hpp"

namespace coop::rep {

void Lane::sent(std::span<const Entry> entries, double now) {
    frames_.push({now, next_++, u32(entries.size()), false});
    for (const Entry& e : entries) entries_.push(e);
}

bool Lane::received(u32 number) {
    if (number > last_) {
        const u32 step = number - last_;
        if (step > 64)
            missing_ = ~u64(0);
        else
            missing_ = (step < 64 ? missing_ << step : 0) | ((u64(1) << (step - 1)) - 1);
        last_ = number;
        return true;
    }
    const u32 back = last_ - number;
    if (back == 0 || back > 64 || !(missing_ >> (back - 1) & 1)) return false;
    missing_ &= ~(u64(1) << (back - 1));
    return true;
}

bool Lane::completes(u32 number, u32 nth, bool last) {
    const u32 first = number - nth;
    auto row = std::ranges::find(rows_, first, &Row::first);
    if (row == rows_.end()) {
        row = std::ranges::min_element(rows_, {}, &Row::first);
        *row = {first};
    }
    row->arrived++;
    if (last) row->all = nth + 1;
    return row->arrived == row->all;
}

}  // namespace coop::rep
