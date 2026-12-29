#include "rep/core.hpp"

#include <algorithm>

#include "base/hash.hpp"
#include "base/log.hpp"
#include "base/mutation.hpp"
#include "rep/client.hpp"
#include "rep/host.hpp"

namespace coop::rep {

std::unique_ptr<Replicator> Replicator::create(Link& link, Listener& listener, std::span<const KindRules> kinds) {
    if (link.self() == kHost) return std::make_unique<Host>(link, listener, kinds);
    return std::make_unique<Client>(link, listener, kinds);
}

Core::Core(Link& link, Listener& listener, std::span<const KindRules> kinds)
    : link_(link), listener_(listener), self_(link.self()), frame_(link.max_unreliable()) {
    for (const KindRules& k : kinds) kinds_[k.kind] = {k, k.kind != 0, 3 * k.spawns_per_second, 0};
    info_[kHost].phase = info_[self_].phase = PeerPhase::Joining;
}

// ---- frame

void Core::receive(double now) {
    const double step = now - (COOP_MUT("a_frame_begins_with_the_flush") ? now_ : received_at_);
    now_ = received_at_ = now;
    host_now_ = link_.host_time(now);
    // A world that was opened before the first frame. Nobody else has heard of it.
    if (!started_) clock_.base = host_now_;
    started_ = true;
    if (self_ == kHost) clock_.now = host_now_;
    // The frame that is nearest to the time of the tick.
    tick_ = now + step / 2 >= next_tick_;
    if (tick_) next_tick_ += kNetworkTick, news_ |= u8(1u << self_);
    if (next_tick_ < now) next_tick_ = now + kNetworkTick;  // after a pause, or when the frames are slower

    close_queue();
    registry_.recycle();
    link_.receive(now, *this);
    read_held();
    for (PlaybackClock& c : clocks_) c.advance(now);
}

void Core::flush(double now) {
    now_ = now;
    if (!ended_) {
        send_ordered();
        for (PeerId p = 0; p < kMaxPeers; p++) {
            if (!here(p) || info_[p].silent) continue;
            send_loose(p);
            send_frames(p);
        }
    }
    news_ = 0;
    has_applied_ = false;
    link_.flush(now);
}

Playback Core::playback(PeerId sender) const {
    if (sender == self_) return {host_now_, host_now_};
    return sender < kMaxPeers ? clocks_[sender].playback() : Playback{};
}

void Core::on_message(PeerId from, Channel channel, Bytes message) {
    if (ended_) return;
    Reader r(message);
    switch (channel) {
        case Channel::Ordered: {
            const u32 first = r.u32();
            if (!r.ok()) return unreadable(from, "message");
            return read_ordered(from, r, first);
        }
        case Channel::Unordered: return read_loose(from, r);
        case Channel::Unreliable: return read_frame(from, r);
    }
}

void Core::on_ended() {
    if (ended_) return;
    ended_ = true;
    audience_ = 0;
    listener_.ended();
}

Stats Core::stats() const {
    Stats s = stats_;
    s.entities = registry_.size();
    for (const Line& l : lines_) s.frames_lost += l.lane.lost_so_far();
    return s;
}

// ---- what the features do

bool Core::fits(const KindRules& rules, Bytes info, std::span<const FieldValue> state) {
    if (info.size() > rules.max_info || state.size() > kMaxStateFields) return false;
    size_t all = info.size();
    for (const FieldValue& f : state) {
        if (f.value.size() > std::min(rules.max_state, kMaxStateValue)) return false;
        all += f.value.size();
    }
    return all <= kMaxOperation;
}

bool Core::fits(const Record& r, std::span<const FieldValue> state) const {
    size_t fields = r.fields.all().size();
    if (r.local)
        for (const Fields::Field& f : r.local->fields.all()) fields += !r.fields.find(f.id);
    for (const FieldValue& f : state) fields += !r.fields.find(f.field) && !(r.local && r.local->fields.find(f.field));
    return fields <= kMaxStateFields && fits(*rules(r.kind), {}, state);
}

bool Core::allowed_now(KindState& k) {
    const double most = 3 * k.rules.spawns_per_second;
    if (most <= 0) return true;
    k.allowance = std::min(k.allowance + (now_ - k.filled_at) * k.rules.spawns_per_second, most);
    k.filled_at = now_;
    if (k.allowance < 1) return false;
    k.allowance -= 1;
    return true;
}

EntityId Core::spawn(Kind kind, Bytes info, std::span<const FieldValue> state, std::span<const FieldValue> stream) {
    const KindRules* rule = rules(kind);
    if (!in_world() || !rule || !(rule->anyone_creates || self_ == kHost) || !fits(*rule, info, state)) return kNoEntity;
    if (registry_.size() >= kMaxEntities || counter_ == kMaxEntityCounter || stream.size() > kMaxStreamFields) return kNoEntity;
    size_t streamed = 0;
    for (const FieldValue& f : stream) {
        if (f.value.size() > kMaxStreamValue) return kNoEntity;
        streamed += f.value.size();
    }
    if (streamed > kMaxStreamBytes) return kNoEntity;
    if (!allowed_now(kinds_[kind])) {
        COOP_WARN("rep: too many new entities of kind %s", rule->name);
        return kNoEntity;
    }
    Record& r = registry_.add(make_entity_id(self_, ++counter_), kind);
    r.confirmed_owner = r.owner = self_;
    r.info_bytes.assign(info.begin(), info.end());
    for (const FieldValue& f : state)
        if (!f.value.empty()) r.fields.put(f.field, f.value);
    r.base.renew(++life_);
    for (const FieldValue& f : stream)
        if (!f.value.empty()) r.base.store(r.base.find_or_add(f.field), f.value, clock_.time(clock_.stamp(host_now_)), 0);
    created(r);
    return r.id;
}

bool Core::despawn(EntityId id) {
    Record* r = shown(id);
    if (!r || !in_world() || (r->owner != self_ && self_ != kHost)) return false;
    r->user = nullptr;
    end(*r);
    return true;
}

bool Core::set_state(EntityId id, std::span<const FieldValue> fields) {
    Record* r = shown(id);
    if (!r || !in_world() || r->owner != self_ || !fits(*r, fields)) return false;
    // Copied, because a value can be a view of something that is changed here.
    size_t bytes = 0;
    for (const FieldValue& f : fields) bytes += f.value.size();
    copy_.clear();
    copy_.reserve(bytes);
    FieldValue changed[kMaxStateFields];
    size_t n = 0;
    for (const FieldValue& f : fields) {
        if (std::ranges::equal(f.value, r->state(f.field))) continue;
        const size_t at = copy_.size();
        copy_.insert(copy_.end(), f.value.begin(), f.value.end());
        changed[n++] = {f.field, Bytes(copy_).subspan(at)};
    }
    if (n > 0) change(*r, {changed, n});
    return true;
}

bool Core::set_stream(EntityId id, FieldId field, Bytes value, double sample_time) {
    Record* r = shown(id);
    if (!r || !in_world() || r->owner != self_ || value.size() > kMaxStreamValue) return false;
    StreamSet& s = r->shown();
    int i = s.find(field);
    if (std::ranges::equal(value, i >= 0 ? s.value(i) : Bytes())) return true;
    if (s.bytes() + value.size() > kMaxStreamBytes) return false;
    if (i < 0) i = s.find_or_add(field);
    if (i < 0) return false;
    s.store(i, value, clock_.time(clock_.stamp(sample_time)), 0);
    s.written.set(i);
    Mask one;
    one.set(i);
    mark(*r, one);
    return true;
}

/// Empty unless all of them can be found, each once.
std::span<Record*> Core::look_up(std::span<const EntityId> ids, std::span<Record*> room) const {
    if (!in_world() || ids.size() > room.size()) return {};
    size_t n = 0;
    for (EntityId id : ids) {
        Record* r = shown(id);
        if (!r || std::ranges::find(room.first(n), r) != room.first(n).end()) return {};
        room[n++] = r;
    }
    return room.first(n);
}

bool Core::claim(std::span<const EntityId> ids, Bytes args) {
    Record* room[kMaxGroup];
    const Group group = look_up(ids, room);
    if (group.empty() || args.size() > kMaxArgs) return false;
    for (const Record* r : group)
        if (!rules(r->kind)->claimable || (r->giving() && !COOP_MUT("claimed_back_at_once"))) return false;
    return take(group, args);
}

bool Core::give(std::span<const EntityId> ids, PeerId to, Bytes args) {
    Record* room[kMaxGroup];
    const Group group = look_up(ids, room);
    if (group.empty() || args.size() > kMaxArgs || (to != kHost && phase(to) != PeerPhase::InWorld)) return false;
    if (self_ != kHost && to == self_) return false;
    for (const Record* r : group)
        if (r->owner != self_ && self_ != kHost) return false;
    pass(group, to, args);
    return true;
}

bool Core::send_event(EntityId about, EventKind kind, Bytes bytes, Audience audience, Delivery how) {
    const Record* r = shown(about);
    if (!in_world() || bytes.size() > kMaxEventBytes || (about != kNoEntity && !r)) return false;
    if (audience.to == Audience::To::Owner && (!r || r->owner == self_)) return false;
    if (audience.to == Audience::To::Peer && (audience.peer == self_ || phase(audience.peer) != PeerPhase::InWorld)) return false;
    const wire::Event e{self_, audience, about, kind, host_now_, bytes};
    if (how == Delivery::Ordered)
        say(e);
    else if (self_ == kHost)
        heard(kHost, e);
    else
        post_loose(kHost, e);
    return true;
}

void Core::visit(Kind kind, void (*f)(void* context, Entity&), void* context) {
    registry_.each(kind, [&](Record& r) {
        if (!r.hidden()) f(context, r);
    });
}

// ---- operations

void Core::apply_despawn(PeerId from, Record& r) {
    const bool was_hidden = r.hidden();
    registry_.remove(r);
    if (from != self_ && !was_hidden) listener_.despawned(r);
}

void Core::apply_state(PeerId from, Record& r, std::span<const FieldValue> fields) {
    for (const FieldValue& f : fields) {
        if (!f.value.empty())
            r.fields.put(f.field, f.value);
        else if (Fields::Field* old = r.fields.find(f.field))
            r.fields.drop(*old);
    }
    if (from == self_) {
        if (!r.local) return;
        for (const FieldValue& f : fields)
            if (Fields::Field* own = r.local->fields.find(f.field))
                if (--own->waiting == 0 || COOP_MUT("confirmation_wins")) r.local->fields.drop(*own);
        if (r.local->idle()) registry_.drop_local(r);
        return;
    }
    for (const FieldValue& f : fields)
        if (!r.ended && !r.hidden() && !(r.local && r.local->fields.find(f.field))) listener_.state_changed(r, f.field);
}

void Core::forget_local(Record& r) {
    // What we have streamed as the owner that we still are is not undone. The host has it, or gets it now.
    if (r.local && r.local->claims > 0 && r.confirmed_owner == self_) std::swap(r.base, r.local->ahead);
    if (!COOP_MUT("refused_values_stay")) registry_.drop_local(r);
    r.refresh(self_);
    if (r.owner == self_) mark(r, r.shown().written);
}

Core::Handover Core::change_owner(Record& r, PeerId from, PeerId to, std::span<const StreamValue> values) {
    Handover h{&r, r.owner, r.hidden(), {}};
    if (to != r.confirmed_owner || COOP_MUT("frame_numbers_forgotten")) r.base.other_sender();
    r.epoch = op_;
    r.confirmed_owner = to;
    if (from == self_ && r.local) {
        // We have asked for it. What we have asked for since then stays under way.
        Local& l = *r.local;
        l.owner_requests--;
        if (to == self_) {
            h.changed = l.ahead.take(values);
            if (--l.claims > 0)
                r.base.copy(l.ahead, ++life_);
            else
                std::swap(r.base, l.ahead);
        } else {
            r.base.renew(++life_);
            const Mask changed = r.base.take(values);
            if (l.claims == 0) h.changed = changed;
        }
        if (l.idle()) registry_.drop_local(r);
    } else {
        registry_.drop_local(r);
        r.base.renew(++life_);
        if (self_ != kHost && !COOP_MUT("streams_are_not_passed_on")) r.base.take(values);
    }
    r.refresh(self_);
    if (r.owner == self_ && !COOP_MUT("early_values_forgotten")) mark(r, r.shown().written);
    return h;
}

void Core::announce(PeerId from, std::span<const Handover> group, Bytes args) {
    for (const Handover& h : group) {
        // A callback about one before it can have ended it.
        if (h.r->ended || (h.r->hidden() && !COOP_MUT("speaks_of_what_is_gone"))) continue;
        if (from == self_)
            tell_streamed(*h.r, COOP_MUT("taken_silently") ? Mask() : h.changed);
        else if (h.was_hidden)
            listener_.spawned(*h.r);
        else
            listener_.owner_changed(*h.r, h.before, args);
    }
}

void Core::apply_left(PeerId p) {
    info_[p] = {};
    clocks_[p] = {};
    listener_.peer_left(p);
}

void Core::begin_world(WorldId id, Bytes description, double time_base) {
    registry_.clear();
    world_ = id;
    description_.assign(description.begin(), description.end());
    clock_.base = time_base;
    for (Line& l : lines_)
        if (!COOP_MUT("old_events_in_a_new_world")) l.loose.clear();  // written for the old clock
    audience_ = 0;
    for (PeerInfo& p : info_)
        if (p.phase != PeerPhase::Absent) p.phase = PeerPhase::Loading;
}

void Core::tell(const wire::Event& e) {
    Record* about = shown(e.about);
    if ((e.about != kNoEntity && !about) || phase(e.from) == PeerPhase::Absent) return;
    listener_.event(about, e.kind, e.bytes, e.from, e.time);
}

// ---- contents

void Core::write_streams(Writer& w, const StreamSet& s, const Mask& slots) const {
    StreamValue values[kMaxStreamFields];
    size_t n = 0;
    slots.each(0, [&](int i) {
        values[n++] = {s.slot(i).field, s.slot(i).time, s.value(i)};
        return true;
    });
    wire::write(w, clock_, std::span<const StreamValue>(values, n));
}

void Core::write_content(Writer& w, const Record& r) const {
    w.blob(r.info_bytes, kMaxInfo);
    FieldValue state[kMaxStateFields];
    size_t n = 0;
    for (const Fields::Field& f : r.fields.all()) state[n++] = {f.id, f.value};
    wire::write(w, std::span<const FieldValue>(state, n));
    write_streams(w, r.base, COOP_MUT("contents_without_streams") ? Mask() : r.base.set());
}

void Core::read_content(Reader& r, Content& c) const {
    c.info = r.blob(kMaxInfo);
    c.state = wire::read(r, c.state_room);
    c.stream = wire::read(r, clock_, c.stream_room);
}

void Core::fill(Record& r, const Content& c) {
    r.info_bytes.assign(c.info.begin(), c.info.end());
    r.fields.clear();
    for (const FieldValue& f : c.state) r.fields.put(f.field, f.value);
    r.base.take(c.stream);
}

std::array<Core::Sum, 256> Core::sums() {
    std::array<Sum, 256> sums{};
    registry_.each([&](Record& r) {
        if (!r.confirmed) return;
        u64 state = 0;
        for (const Fields::Field& f : r.fields.all()) state += hash64(f.value, f.id);
        Sum& s = sums[r.kind];
        s.count++;
        s.sum += Digest().add(r.id).add(r.confirmed_owner).add(r.epoch).add(r.info_bytes).add(state).value();
    });
    Digest peers;
    for (const PeerInfo& p : info_) peers.add(u64(p.phase)).add(p.joined);
    sums[0] = {1, peers.value()};
    return sums;
}

}  // namespace coop::rep
