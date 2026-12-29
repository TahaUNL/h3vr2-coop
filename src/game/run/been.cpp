#include "game/run/been.hpp"

#include <algorithm>

#include "base/mutation.hpp"

namespace coop::run {

namespace {
constexpr u8 kFormat = 2;
}

Been::Run* Been::find(u32 number) {
    Run* const at = std::find_if(runs_.begin(), runs_.end(), [&](const Run& r) { return r.number == number; });
    return at != runs_.end() ? at : nullptr;
}

const Been::Run* Been::of(u32 number) const { return const_cast<Been*>(this)->find(number); }

const Been::Run* Been::with(u64 key) const {
    const Run* const at = std::find_if(runs_.begin(), runs_.end(), [&](const Run& r) { return r.key == key; });
    return at != runs_.end() ? at : nullptr;
}

void Been::enter(const Run& run) {
    Run now = run;
    if (Run* before = find(run.number)) {
        now.freed |= before->freed;
        now.own |= before->own;
        if (now.key == 0) now.key = before->key;
        runs_.remove(size_t(before - runs_.begin()));
    } else if (runs_.count == kMostRuns) {
        // The oldest of those in which nobody was freed is the least to be missed.
        size_t at = runs_.count - 1;
        for (size_t i = runs_.count; i-- > 0;)
            if (runs_.items[i].freed == 0) {
                at = i;
                break;
            }
        runs_.remove(at);
    }
    runs_.add(now);
    std::rotate(runs_.begin(), runs_.end() - 1, runs_.end());
}

void Been::frees(int who) {
    if (runs_.count > 0) runs_.items[0].freed |= bit_of(who);
}

u8 Been::hears(const Freed& told) {
    Run* run = find(told.run);
    if (run == nullptr && COOP_MUT("anybody_gets_the_freed")) enter({.number = told.run}), run = find(told.run);
    if (run == nullptr) return 0;
    const u8 news = COOP_MUT("the_shot_one_comes_back_for_nothing") ? told.who : u8(told.who & ~run->freed);
    run->freed |= told.who;
    return news;
}

FreedRuns Been::told() const {
    FreedRuns all;
    for (const Run& run : runs_)
        if (all.count == 0 || (run.freed != 0 && !COOP_MUT("only_the_last_run_counts"))) all.add({run.number, run.freed});
    return all;
}

Been Been::without(u8 who) const {
    Been all = *this;
    for (Run& run : all.runs_) run.freed &= u8(~who);
    return all;
}

void encode(const Been& been, std::vector<u8>& out) {
    Writer w(out);
    w.u8(kFormat);
    w.varint(been.runs().count);
    for (const Been::Run& run : been.runs()) {
        w.u32(run.number);
        w.u8(run.freed);
        w.bools(run.own);
        w.u64(run.key);
    }
    w.varint(been.sets_at_home.count);
    for (const u64 key : been.sets_at_home) w.u64(key);
}

Been decode_been(Bytes bytes) {
    Reader r(bytes);
    if (r.u8() != kFormat) return {};
    Few<Been::Run, kMostRuns> runs;
    for (size_t left = r.count(kMostRuns); left > 0; left--) {
        Been::Run run;
        run.number = r.u32();
        run.freed = r.u8();
        r.bools(run.own);
        run.key = r.u64();
        if (run.number == 0 || run.freed >> kPeople.size() != 0) r.fail();
        runs.add(run);
    }
    Been::Sets sets;
    for (size_t left = r.count(kMostRuns); left > 0; left--) sets.add(r.u64());
    Been been;
    if (!r.done()) return been;
    for (size_t i = runs.count; i-- > 0;) been.enter(runs.items[i]);
    been.sets_at_home = sets;
    return been;
}

}  // namespace coop::run
