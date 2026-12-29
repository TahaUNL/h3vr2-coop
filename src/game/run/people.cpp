#include "game/run/people.hpp"

#include <algorithm>

#include "base/mutation.hpp"

namespace coop::run {

int person_of(std::string_view flag) {
    for (size_t i = 0; i < kPeople.size(); i++)
        if (kPeople[i].flag == flag) return int(i);
    return -1;
}

void write(Writer& w, const FreedRuns& freed) {
    w.u8(u8(freed.count));
    for (const Freed& one : freed) w.u8(one.who), w.u32(one.run);
}

FreedRuns read_freed(Reader& r) {
    FreedRuns freed;
    for (size_t left = r.count(kMostRuns); left > 0 && r.ok(); left--) {
        Freed one;
        one.who = r.u8();
        one.run = r.u32();
        if (one.who >> kPeople.size() != 0 || one.run == 0) r.fail();
        freed.add(one);
    }
    return r.ok() ? freed : FreedRuns{};
}

void encode(const About& about, std::vector<u8>& out) {
    Writer w(out);
    u64 values = about.said;
    for (size_t i = 0; i < kPeople.size() && about.said; i++) values |= u64(std::min(about.values[i], u8(kFound))) << (1 + 2 * i);
    w.varint(values);
    write(w, about.freed);
}

About decode_about(Bytes bytes) {
    Reader r(bytes);
    About about;
    u64 values = r.varint();
    about.said = values & 1;
    values >>= 1;
    for (u8& value : about.values) {
        value = u8(values & 3);
        values >>= 2;
        if (value > kFound) r.fail();
    }
    if (values != 0 || (!about.said && about.values != Values{})) r.fail();
    about.freed = read_freed(r);
    return r.done() ? about : About{};
}

i32 for_all(int who, i32 hosts, std::span<const About> guests) {
    if (COOP_MUT("only_the_host_is_asked")) return hosts;
    i32 least = hosts, most = hosts;
    for (const About& guest : guests) {
        if (!guest.said && !COOP_MUT("silence_means_nobody_found")) continue;
        least = std::min(least, i32(guest.values[size_t(who)]));
        most = std::max(most, i32(guest.values[size_t(who)]));
    }
    return least < kFound && (most >= kLockedUp || COOP_MUT("whom_nobody_knows_is_locked_up")) ? i32(kLockedUp) : hosts;
}

}  // namespace coop::run
