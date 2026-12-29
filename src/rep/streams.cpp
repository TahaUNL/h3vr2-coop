// The part of Core that sends and reads frames, ordered messages and loose events.
#include <algorithm>

#include "base/mutation.hpp"
#include "rep/core.hpp"

namespace coop::rep {

namespace {
constexpr double kTooLate = 1;          // seconds; for loose events
constexpr size_t kSmallestFrame = 80;   // header and one small field
constexpr size_t kEntityHead = 6;       // bytes at most
constexpr size_t kLooseMessage = 65536;
}  // namespace

// ---- ordered messages

void Core::post(PeerId to, u32 number) {
    Line& l = lines_[to];
    if (l.posted.size() + item_.size() > link_.max_reliable()) send_posted(to);
    if (l.posted.empty()) l.posted.resize(4);
    if (l.first == 0) l.first = number;
    l.posted.insert(l.posted.end(), item_.begin(), item_.end());
}

void Core::send_posted(PeerId to) {
    Line& l = lines_[to];
    if (l.posted.empty()) return;
    Writer(std::span(l.posted).first(4)).u32(l.first);
    link_.send(to, Channel::Ordered, l.posted);
    stats_.ordered_bytes += l.posted.size();
    l.posted.clear();
    l.first = 0;
}

void Core::reset_line(PeerId p) {
    stats_.frames_lost += lines_[p].lane.lost_so_far();
    lines_[p] = {};
    clocks_[p] = {};
    news_ &= u8(~(1u << p));
    std::erase_if(held_, [&](const Held& h) { return h.from == p; });
}

// ---- loose events

void Core::post_loose(PeerId to, const wire::Event& e) {
    if (lines_[to].loose.size() > kLooseMessage) send_loose(to);
    Writer w(lines_[to].loose);
    wire::write(w, clock_, e);
}

void Core::send_loose(PeerId to) {
    std::vector<u8>& events = lines_[to].loose;
    if (events.empty()) return;
    item_.clear();
    Writer w(item_);
    w.varint(op_);
    w.varint(requests_);
    w.raw(events);
    link_.send(to, Channel::Unordered, item_);
    stats_.loose_bytes += item_.size();
    events.clear();
}

void Core::read_loose(PeerId from, Reader& r) {
    const OpNumber op = wire::number<u32>(r);
    const u32 requests = wire::number<u32>(r);
    if (!r.ok()) return unreadable(from, "loose message");
    const When when = COOP_MUT("loose_never_waits") ? When::Now : readable(from, op, requests);
    if (when == When::Now) return read_events(from, r);
    if (when == When::Never) return;
    const Bytes events = r.rest();
    held_.push_back({from, op, requests, now_ + kTooLate, {events.begin(), events.end()}});
}

void Core::read_held() {
    for (size_t i = 0; i < held_.size();) {
        const When when = readable(held_[i].from, held_[i].op, held_[i].requests);
        if (when == When::Later && now_ < held_[i].until) {
            i++;
            continue;
        }
        const Held h = std::move(held_[i]);
        held_.erase(held_.begin() + std::ptrdiff_t(i));
        Reader r(h.events);
        if (when == When::Now) read_events(h.from, r);
    }
}

void Core::read_events(PeerId from, Reader& r) {
    const WorldId world = world_;
    while (r.remaining() > 0 && world_ == world) {
        const wire::Event e = wire::read_event(r, clock_);
        if (!r.ok()) return unreadable(from, "loose event");
        if (host_now_ - e.time <= kTooLate) heard(from, e);
    }
}

// ---- frames, out

void Core::mark(Record& r, const Mask& slots) {
    const u8 to = receivers(r);
    for (int p = 0; p < kMaxPeers; p++)
        if (to >> p & 1) r.shown().dirty[p].add(slots);
    if (to != 0 && !r.queued) {
        r.queued = true;
        queue_.push_back(&r);
    }
}

/// Takes those out of the queue that have nothing to send.
void Core::close_queue() {
    std::erase_if(queue_, [&](Record* r) {
        const u8 to = r->ended ? 0 : receivers(*r);
        for (int p = 0; p < kMaxPeers; p++)
            if ((to >> p & 1) && r->shown().dirty[p].any()) return false;
        r->queued = false;
        return true;
    });
}

void Core::lost(PeerId to, const Lane::Entry& e) {
    Record* r = registry_.find(e.id);
    if (!r || !here(to) || COOP_MUT("losses_ignored")) return;
    StreamSet* s = r->base.life == e.life ? &r->base : r->local && r->local->ahead.life == e.life ? &r->local->ahead : nullptr;
    if (!s) return;
    s->dirty[to].add(e.slots);
    mark(*r, {});
}

struct Core::FrameWriter {
    Core& core;
    const PeerId to;
    const u8 news;  // whose time goes on with these frames, as bits
    size_t budget;
    Writer w{std::span<u8>()};
    bool open = false;
    u32 sent = 0;       // frames
    size_t row_at = 0;  // where the place in the row is
    u32 time = 0;       // of the field before

    bool begin() {
        const size_t room = std::min(budget, core.frame_.size());
        if (room < kSmallestFrame) return false;
        w = Writer(std::span(core.frame_).first(room));
        w.varint(core.lines_[to].lane.next_number());
        w.varint(core.op_);
        w.varint(core.requests_);
        core.lines_[to].lane.write_ack(w);
        w.u32(time = core.clock_.stamp(core.host_now_));
        write_news();
        core.entries_.clear();
        return open = true;
    }

    /// Whose time goes on, for whom of them nothing is missing here, and how far. The place of this frame in the row.
    void write_news() {
        const size_t at = w.size();
        w.u8(news);
        if (news == 0) return;
        for (PeerId p = 0; p < kMaxPeers; p++) {
            if (!(news >> p & 1)) continue;
            const PlaybackClock& clock = core.clocks_[p];
            if (p == core.self_ || clock.playback().newest == clock.said()) core.frame_[at] |= u8(0x10 << p);
            if (p != core.self_) w.zigzag(i64(core.clock_.stamp(clock.said())) - i64(time));
        }
        row_at = w.size();
        w.varint(u64(sent) << 1);
    }

    void end(bool all_said = false) {
        if (open && !core.entries_.empty()) send(all_said);
        open = false;
    }

    /// `all_said`: it is the last one of the row, and nothing is left for which there was no room.
    void send(bool all_said) {
        if ((all_said || COOP_MUT("says_that_it_is_all")) && news != 0) core.frame_[row_at] |= 1;
        core.lines_[to].lane.sent(core.entries_, core.now_);
        core.link_.send(to, Channel::Unreliable, w.bytes());
        core.stats_.frames++;
        core.stats_.frame_bytes += w.size();
        budget -= std::min(budget, w.size());
        sent++;
    }

    bool field(const StreamSet& s, int i) {
        const Writer::Mark before = w.mark();
        const u32 stamp = core.clock_.stamp(s.slot(i).time);
        w.varint(u64(s.slot(i).field) << 1 | u64(stamp != time));
        if (stamp != time) w.zigzag(i64(stamp) - i64(time));
        w.u8(s.slot(i).size);
        w.raw(s.value(i));
        if (!w.ok()) {
            w.rewind(before);
            return false;
        }
        time = stamp;
        return true;
    }

    /// False when the budget is used up.
    bool entity(Record& r) {
        StreamSet& s = r.shown();
        Mask& dirty = s.dirty[to];
        int next = r.resume[to];
        while (dirty.any()) {
            if (!open && !begin()) break;
            const Writer::Mark start = w.mark();
            w.varint(r.id);
            const size_t count_at = w.size();
            w.u8(0);
            u8 count = 0;
            Mask written;
            if (w.ok()) dirty.each(next, [&](int i) {
                if (!field(s, i)) {
                    next = i;
                    return false;
                }
                written.set(i);
                count++;
                return true;
            });
            if (count == 0) {
                w.rewind(start);
                const bool was_empty = core.entries_.empty();
                end();
                if (was_empty) break;  // what is left of the budget is too little for this one
                continue;
            }
            core.frame_[count_at] = count;
            core.entries_.push_back({r.id, s.life, written});
            core.stats_.values += count;
            dirty.remove(written);
            if (dirty.any()) end();
        }
        if (dirty.any()) {
            r.resume[to] = u8(next);
            return false;
        }
        r.resume[to] = 0;
        r.sent_at[to] = core.now_;
        return true;
    }
};

void Core::send_frames(PeerId to) {
    waiting_.clear();
    size_t bytes = kSmallestFrame;
    for (Record* r : queue_) {
        if (r->ended || !(receivers(*r) >> to & 1) || !r->shown().dirty[to].any() || !may_send(*r, to)) continue;
        waiting_.push_back({r, 0});
        bytes += r->shown().bytes_waiting(to) + kEntityHead;
    }
    if (COOP_MUT("time_goes_on_between_ticks")) news_ |= u8(1u << self_);
    FrameWriter out{*this, to, u8(news_ & ~(1u << to)), link_.budget(to)};
    if (bytes > out.budget) {
        for (Waiting& x : waiting_) x.score = std::max(listener_.priority(*x.r, to), 0.0f) * float(now_ - x.r->sent_at[to]);
        std::ranges::sort(waiting_, [](const Waiting& a, const Waiting& b) { return a.score != b.score ? a.score > b.score : a.r->id < b.r->id; });
    }
    const bool all_said = std::ranges::all_of(waiting_, [&](const Waiting& x) { return out.entity(*x.r); });
    out.end(all_said);
    if (out.sent > 0 || !(out.news || has_applied_) || COOP_MUT("says_nothing_at_rest")) return;
    out.budget = frame_.size();
    if (out.begin()) out.send(all_said);
}

// ---- frames, in

void Core::tell_streamed(Record& r, const Mask& changed) {
    // A callback can claim it and write some of these itself. The slots stay the same.
    changed.each(0, [&](int i) {
        if (!r.ended && !r.hidden() && !r.shown().written.test(i)) listener_.streamed(r, r.shown().slot(i).field);
        return true;
    });
}

void Core::read_frame(PeerId from, Reader& r) {
    const u32 number = wire::number<u32>(r);
    const OpNumber op = wire::number<u32>(r);
    const u32 requests = wire::number<u32>(r);
    const u32 last = wire::number<u32>(r);
    const u64 missing = r.varint();
    u32 time = r.u32(), said[kMaxPeers] = {};
    const u8 news = r.u8();
    for (PeerId p = 0; p < kMaxPeers; p++)
        if (news >> p & 1) said[p] = p == from ? time : time + u32(r.zigzag());
    const u32 row = news != 0 ? wire::number<u32>(r) : 0;
    Lane& lane = lines_[from].lane;
    if (!r.ok() || number <= row >> 1 || last >= lane.next_number()) return unreadable(from, "frame");
    if (!COOP_MUT("acks_ignored")) lane.acknowledged(last, missing, [&](const Lane::Entry& e) { lost(from, e); });
    reported(from, op);
    if (!lane.received(number)) return;
    const bool newest = number == lane.last_received() || COOP_MUT("late_frames_set_the_clock");
    const bool all_here = news != 0 && (lane.completes(number, row >> 1, row & 1) || (COOP_MUT("holes_are_not_noticed") && (row & 1)));
    for (PeerId p = 0; p < kMaxPeers && readable(from, op, 0) != When::Never; p++) {
        if (!(news >> p & 1) || (p != from && (self_ == kHost || op < info_[p].joined || COOP_MUT("others_are_not_heard")))) continue;
        const double t = clock_.time(said[p]);
        const bool is_new = newest && clocks_[p].heard(t, now_);
        if (all_here && ((news >> (4 + p) & 1) || COOP_MUT("relays_more_than_it_has"))) clocks_[p].complete(t);
        // Said once, with the values that came with it. Later the others could not tell whether they have those.
        if (self_ == kHost && (is_new || COOP_MUT("says_it_again"))) news_ |= u8(1u << p);
    }

    while (r.remaining() > 0) {
        Record* e = registry_.find(wire::number<EntityId>(r));
        if (e && !counts(*e, from, op, requests)) e = nullptr;
        Mask changed;
        for (int left = r.u8(); left > 0; left--) {
            const u64 field = r.varint();
            if (field & 1) time += u32(r.zigzag());
            const Bytes value = r.raw(r.u8());
            if (!r.ok() || field >> 1 > 0xFFFF) return unreadable(from, "frame");
            const int i = e ? e->base.find_or_add(FieldId(field >> 1)) : -1;
            if (i < 0 || (number <= e->base.slot(i).frame && !COOP_MUT("older_frame_wins"))) continue;
            if (e->base.store(i, value, clock_.time(time), number)) changed.set(i);
        }
        if (!r.ok()) return unreadable(from, "frame");
        if (!changed.any()) continue;
        if (self_ == kHost) mark(*e, changed);
        if (&e->shown() == &e->base) tell_streamed(*e, changed);
    }
}

}  // namespace coop::rep
