// What my player has done to targets, on its way to the host.
#pragma once

#include <algorithm>
#include <vector>

#include "base/mutation.hpp"
#include "game/ranges/messages.hpp"

namespace coop::ranges {

/// Collects acts for the next message. Messages are numbered; the host answers with the number of the last one that he
/// has dealt with.
class Outbox {
public:
    static constexpr size_t kMost = 64;  // acts in one message

    /// The number of the message that it goes with.
    u32 add(const Act& act) {
        acts_.push_back(act);
        return sent_ + 1 + u32((acts_.size() - 1) / kMost);
    }
    bool empty() const { return acts_.empty(); }
    /// The number of the message with the newest act in it, or of the last one that has gone.
    u32 last() const { return sent_ + u32((acts_.size() + kMost - 1) / kMost); }
    /// `send(Bytes)`: false when it cannot be sent now; the rest waits. How many acts have gone.
    template <class F>
    u32 flush(F&& send) {
        u32 gone = 0;
        while (!acts_.empty()) {
            const size_t count = std::min(acts_.size(), kMost);
            bytes_.clear();
            Writer w(bytes_);
            w.varint(sent_ + 1);
            for (size_t i = 0; i < count; i++) write(w, acts_[i]);
            if (!send(Bytes(bytes_))) break;
            sent_++;
            gone += u32(count);
            acts_.erase(acts_.begin(), acts_.begin() + std::ptrdiff_t(count));
        }
        return gone;
    }
    /// What waits is never sent. The numbers go on, so that a late answer cannot be taken for a newer one.
    void drop() { acts_.clear(); }

private:
    std::vector<Act> acts_;
    std::vector<u8> bytes_;
    u32 sent_ = 0;
};

/// An act on one target that the host has not answered: until he does, my own game is right about it.
struct Asked {
    static constexpr double kPatience = 5;  // seconds; a host who is there answers within a round trip

    u32 message = 0;  // 0: nothing is under way
    double since = 0;

    void ask(u32 number, double now) { *this = {number, now}; }
    void answered(u32 number) {
        if (message <= number) message = 0;
    }
    /// `silent`: nothing is heard of the host for the moment.
    bool waiting(double now, bool silent) {
        if (silent && !COOP_MUT("silence_is_an_answer")) since = now;
        if (message != 0 && now - since > kPatience && !COOP_MUT("waits_for_ever")) message = 0;
        return message != 0;
    }
};

}  // namespace coop::ranges
