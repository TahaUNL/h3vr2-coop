#include "game/run/slow_motion.hpp"

#include <algorithm>

#include "base/mutation.hpp"

namespace coop::run {

Slowdown trimmed(Slowdown slow) {
    slow.ease_in = std::clamp(slow.ease_in, 0.0f, std::max(slow.duration, 0.0f));
    slow.ease_out = std::clamp(slow.ease_out, 0.0f, std::max(slow.duration, 0.0f));
    return slow;
}

bool SlowMotion::add(Slowdown slow, double host_time) {
    if (!sensible(slow)) return false;
    slow.number = last_ + 1;
    slow.start = host_time;
    if (!list_.add(slow)) return false;
    last_++;
    return true;
}

bool SlowMotion::prune(double host_time) {
    const size_t before = list_.count;
    for (size_t i = list_.count; i-- > 0;)
        if (host_time >= list_.items[i].start + double(list_.items[i].duration)) list_.remove(i);
    return list_.count != before;
}

void SlowMotion::play(const Slowdowns& list, double host_time, scene::Port& port) {
    for (const Slowdown& slow : list) {
        if (slow.number <= played_ && !COOP_MUT("slow_again_and_again")) continue;
        played_ = std::max(played_, slow.number);
        const double gone = std::max(host_time - slow.start, 0.0);
        if (gone >= double(slow.duration)) continue;
        port.slow_down(slow.speed, slow.duration, slow.ease_in, slow.ease_out, float(-gone));
    }
}

}  // namespace coop::run
