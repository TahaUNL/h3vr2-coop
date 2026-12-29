#include "rep/host.hpp"

#include <algorithm>

#include "base/log.hpp"
#include "base/mutation.hpp"

namespace coop::rep {

using wire::Ask;
using wire::No;
using wire::Op;

namespace {
constexpr double kDigestEvery = 5;  // seconds
constexpr size_t kPart = 256 * 1024;
}  // namespace

// ---- operations

Writer Host::begin(Op op, PeerId from) {
    item_.clear();
    Writer w(item_);
    w.u8(u8(u8(op) | from << 4));
    return w;
}

void Host::publish() {
    op_++;
    stats_.operations++;
    for (PeerId p = 1; p < kMaxPeers; p++)
        if (here(p)) post(p, op_);
}

void Host::add(PeerId from, Record& r) {
    Writer w = begin(Op::Spawn, from);
    w.varint(r.id);
    w.u8(r.kind);
    write_content(w, r);
    publish();
    r.epoch = op_;
    r.confirmed = true;
    for (PeerId p = 0; p < kMaxPeers; p++)
        if (p != from) r.surprise[p] = op_;
    if (from != kHost) listener_.spawned(r);
}

void Host::set(PeerId from, Record& r, std::span<const FieldValue> fields) {
    Writer w = begin(Op::State, from);
    w.varint(r.id);
    wire::write(w, fields);
    publish();
    apply_state(from, r, fields);
}

void Host::move(PeerId from, PeerId to, Group group, Bytes args, u32 request) {
    EntityId ids[kMaxGroup];
    for (size_t i = 0; i < group.size(); i++) ids[i] = group[i]->id;
    Writer w = begin(Op::Owner, from);
    w.u8(to);
    wire::write(w, std::span<const EntityId>(ids, group.size()));
    w.blob(args, kMaxArgs);
    for (const Record* r : group) write_streams(w, r->base, r->base.set());
    publish();
    Handover all[kMaxGroup];
    for (size_t i = 0; i < group.size(); i++) {
        all[i] = change_owner(*group[i], from, to, {});
        for (PeerId p = 0; p < kMaxPeers; p++)
            if (p != from) group[i]->surprise[p] = op_;
        group[i]->by_request = COOP_MUT("any_request_will_do") ? 0 : request;
    }
    Core::announce(from, {all, group.size()}, args);
}

void Host::remove(PeerId from, Record& r) {
    Writer w = begin(Op::Despawn, from);
    w.varint(r.id);
    publish();
    apply_despawn(from, r);
}

void Host::end(Record& r) { remove(kHost, r); }

bool Host::take(Group group, Bytes args) {
    Entity* entities[kMaxGroup];
    std::ranges::copy(group, entities);
    if (!listener_.approve(kHost, {entities, group.size()}, args)) return false;
    move(kHost, kHost, group, args);
    return true;
}

// ---- requests

void Host::read_ordered(PeerId from, Reader& r, u32 first) {
    Peer& p = peers_[from];
    if (p.thrown_out) return;
    if (first != 0 && first != p.handled + 1) return unreadable(from, "number of a request");
    while (r.remaining() > 0 && !p.thrown_out) {
        const Ask ask = r.enumeration(Ask::Last);
        if (r.ok()) read_request(from, ask, r);
        if (!r.ok()) unreadable(from, "request");
    }
}

/// Counts a request. False when it was made before the last snapshot: nobody waits for the answer.
bool Host::counted(PeerId from) {
    Peer& p = peers_[from];
    p.handled++;
    return info_[from].phase == PeerPhase::InWorld && (p.asks_from >= p.snapshot || COOP_MUT("old_requests_count"));
}

bool Host::alive(PeerId from, const Record& r) const {
    return peers_[from].asks_from >= r.surprise[from] || COOP_MUT("surprises_ignored");
}

void Host::read_request(PeerId from, Ask ask, Reader& r) {
    Peer& p = peers_[from];
    switch (ask) {
        case Ask::Seen: {
            const OpNumber op = wire::number<u32>(r);
            if (op > op_ || op < p.asks_from) return r.fail();
            p.asks_from = op;
            reported(from, op);
            return;
        }
        case Ask::Ready:
            if (r.u16() == world_ && r.ok() && info_[from].phase == PeerPhase::Loading) p.ready = true;
            return;
        case Ask::Resync:
            if (info_[from].phase == PeerPhase::InWorld) p.repair = true;
            return;
        case Ask::Event: {
            wire::Event e = wire::read_event(r, clock_);
            e.from = from;
            if (r.ok() && info_[from].phase == PeerPhase::InWorld && p.asks_from >= p.snapshot) pass_on(e, Delivery::Ordered);
            return;
        }
        case Ask::Spawn: return asked_to_spawn(from, r);
        case Ask::Claim: return asked_to_move(from, true, r);
        case Ask::Give: return asked_to_move(from, false, r);
        case Ask::Despawn:
        case Ask::State: {
            const EntityId id = wire::number<EntityId>(r);
            FieldValue room[kMaxStateFields];
            const auto fields = ask == Ask::State ? wire::read(r, room) : std::span<FieldValue>();
            if (!r.ok() || !counted(from)) return;
            Record* e = registry_.find(id);
            if (!e || !alive(from, *e)) return refuse(from, No::TooLate, {&id, 1});
            if (e->confirmed_owner != from) return refuse(from, No::NotYours, {&id, 1});
            if (ask == Ask::Despawn) return remove(from, *e);
            if (!fits(*e, fields)) return refuse(from, No::NotAllowed, {&id, 1});
            return set(from, *e, fields);
        }
    }
}

void Host::asked_to_spawn(PeerId from, Reader& r) {
    const EntityId id = wire::new_id(r);
    const Kind kind = r.u8();
    Content c;
    read_content(r, c);
    if (id != make_entity_id(from, counters_[from] + 1)) r.fail();
    if (!r.ok()) return;
    counters_[from]++;
    if (!counted(from)) return;
    const KindRules* rule = rules(kind);
    if (!rule || !rule->anyone_creates || !fits(*rule, c.info, c.state)) return refuse(from, No::NotAllowed, {&id, 1});
    if (registry_.size() >= kMaxEntities) return refuse(from, No::TooMany, {&id, 1});
    Record& e = registry_.add(id, kind);
    e.confirmed_owner = e.owner = from;
    e.base.renew(++life_);
    fill(e, c);
    add(from, e);
}

void Host::asked_to_move(PeerId from, bool claim, Reader& r) {
    const PeerId to = claim ? from : r.u8();
    EntityId room[kMaxGroup];
    const std::span<const EntityId> ids = wire::read(r, room);
    const Bytes args = r.blob(kMaxArgs);
    if (ids.empty() || to >= kMaxPeers || (!claim && to == from)) r.fail();
    // With a gift comes what the giver has streamed, for each entity.
    Reader streams = r;
    StreamValue values[kMaxStreamFields];
    for (size_t i = 0; i < ids.size() && !claim; i++) wire::read(r, clock_, values);
    if (!r.ok() || !counted(from)) return;

    Record* group[kMaxGroup];
    Entity* entities[kMaxGroup];
    for (size_t i = 0; i < ids.size(); i++) {
        Record* e = registry_.find(ids[i]);
        if (!e || !alive(from, *e)) return refuse(from, No::TooLate, ids, args);
        if (claim && !rules(e->kind)->claimable) return refuse(from, No::NotAllowed, ids, args);
        if (!claim && e->confirmed_owner != from) return refuse(from, No::NotYours, ids, args);
        entities[i] = group[i] = e;
    }
    if (claim && !listener_.approve(from, {entities, ids.size()}, args)) return refuse(from, No::NotApproved, ids, args);
    if (!claim && to != kHost && !here(to)) return refuse(from, No::ReceiverGone, ids, args);
    for (size_t i = 0; i < ids.size() && !claim && !COOP_MUT("last_values_stay_behind"); i++)
        for (const StreamValue& v : wire::read(streams, clock_, values))
            if (const int slot = group[i]->base.find_or_add(v.field); slot >= 0) group[i]->base.store(slot, v.value, v.time, 0);
    move(from, to, {group, ids.size()}, args, claim ? peers_[from].handled : 0);
}

void Host::refuse(PeerId from, No reason, std::span<const EntityId> ids, Bytes args) {
    // Not those that a surprise has taken from it already. One that is not here is a creation refused now, or
    // it has ended there too.
    EntityId lost[kMaxGroup];
    size_t n = 0;
    for (EntityId id : ids)
        if (const Record* e = registry_.find(id); !e || alive(from, *e)) lost[n++] = id;
    COOP_DEBUG("rep: refused a request of peer %d: %s", from, wire::name(reason));
    Writer w = begin(Op::Refused, from);
    w.u8(u8(reason));
    wire::write(w, std::span<const EntityId>(lost, n));
    w.blob(args, kMaxArgs);
    publish();
    stats_.refused++;
    for (EntityId id : std::span(lost, n))
        if (Record* e = registry_.find(id); e && !COOP_MUT("refusal_is_no_surprise")) e->surprise[from] = op_;
}

// ---- events

void Host::heard(PeerId from, wire::Event e) {
    e.from = from;
    pass_on(e, Delivery::Loose);
}

void Host::pass_on(const wire::Event& e, Delivery how) {
    const Record* about = e.about != kNoEntity ? registry_.find(e.about) : nullptr;
    if (e.about != kNoEntity && !about) return;
    u32 to = 0;
    switch (e.audience.to) {
        case Audience::To::Others: to = ~(1u << e.from); break;
        case Audience::To::Owner: to = about ? 1u << about->confirmed_owner : 0; break;
        case Audience::To::Peer: to = e.audience.peer < kMaxPeers ? 1u << e.audience.peer : 0; break;
    }
    if (how == Delivery::Ordered) {
        Writer w = begin(Op::Event, e.from);
        wire::write(w, clock_, e);
    }
    for (PeerId p = 1; p < kMaxPeers; p++) {
        if (!(to >> p & 1) || !here(p)) continue;
        if (how == Delivery::Ordered)
            post(p, 0);
        else if (!info_[p].silent)
            post_loose(p, e);
    }
    if (to & 1) tell(e);
}

// ---- streams

void Host::reported(PeerId from, OpNumber op) {
    if (op > op_) return unreadable(from, "operation from the future");
    peers_[from].seen = std::max(peers_[from].seen, op);
}

bool Host::may_send(const Record& r, PeerId to) const {
    return peers_[to].seen >= std::max(r.epoch, peers_[to].snapshot) || COOP_MUT("streams_go_ahead");
}

bool Host::counts(const Record& r, PeerId from, OpNumber op, u32 requests) const {
    if (!here(from) || r.confirmed_owner != from) return false;
    if (COOP_MUT("old_frames_count")) return true;
    return op >= std::max(r.surprise[from], peers_[from].snapshot) && requests >= r.by_request;
}

Core::When Host::readable(PeerId from, OpNumber op, u32 requests) const {
    if (requests > peers_[from].handled) return When::Later;
    return here(from) && op >= peers_[from].snapshot ? When::Now : When::Never;
}

// ---- peers

void Host::unreadable(PeerId from, const char* what) {
    if (peers_[from].thrown_out) return;
    COOP_ERROR("rep: cannot read a %s of peer %d", what, from);
    peers_[from].thrown_out = true;
    link_.drop(from);
}

void Host::on_joined(PeerId p) {
    peers_[p] = {};
    reset_line(p);
    begin(Op::Joined, p);
    publish();
    info_[p] = {world_ ? PeerPhase::Loading : PeerPhase::Joining, false, op_};
    if (world_) send_world(p);
    listener_.peer_joined(p);
}

void Host::on_left(PeerId p) {
    audience_ &= u8(~(1u << p));
    if (COOP_MUT("forgets_him_first")) peers_[p] = {};
    reset_line(p);
    info_[p].phase = PeerPhase::Absent;  // so that no callback gives him anything
    std::vector<Record*> his;
    registry_.each([&](Record& r) {
        if (r.confirmed_owner == p) his.push_back(&r);
    });
    for (Record* r : his) {
        if (r->ended || r->confirmed_owner != p || COOP_MUT("leaver_keeps_things")) continue;
        if (rules(r->kind)->when_owner_leaves == KindRules::Orphan::Despawn)
            remove(p, *r);
        else
            move(p, kHost, {&r, 1}, {});
    }
    peers_[p] = {};
    begin(Op::Left, p);
    publish();
    apply_left(p);
}

void Host::on_silent(PeerId p, bool silent) {
    info_[p].silent = silent;
    begin(Op::Silent, p).u8(silent);
    for (PeerId other = 1; other < kMaxPeers; other++)
        if (other != p && here(other)) post(other, 0);
    listener_.peer_silent(p, silent);
}

// ---- worlds

WorldId Host::open_world(Bytes description) {
    if (ended_ || description.size() > kMaxDescription) return 0;
    begin_world(WorldId(world_ == 0xFFFF ? 1 : world_ + 1), description, host_now_);
    ready_ = false;
    for (PeerId p = 1; p < kMaxPeers; p++) {
        peers_[p].ready = peers_[p].repair = false;
        if (info_[p].phase != PeerPhase::Absent) send_world(p);
    }
    listener_.world_opened();
    return world_;
}

void Host::send_world(PeerId to) {
    Writer w = begin(Op::World, kHost);
    w.u16(world_);
    w.f64(clock_.base);
    w.blob(description_, kMaxDescription);
    post(to, 0);
}

bool Host::world_ready(WorldId id) {
    if (!in_world() || id != world_ || ready_) return false;
    ready_ = true;
    info_[kHost].phase = PeerPhase::InWorld;
    return true;
}

void Host::send_ordered() {
    for (PeerId p = 1; p < kMaxPeers && ready_; p++)
        if (info_[p].phase == PeerPhase::Loading ? peers_[p].ready : peers_[p].repair) send_snapshot(p);
    if (audience_ != 0 && now_ >= next_digest_) {
        next_digest_ = now_ + kDigestEvery;
        send_digest();
    }
    for (PeerId p = 1; p < kMaxPeers; p++) send_posted(p);
}

void Host::send_snapshot(PeerId to) {
    send_posted(to);
    audience_ &= u8(~(1u << to));
    begin(Op::Entered, to);
    publish();
    audience_ |= u8(1u << to);
    info_[to].phase = PeerPhase::InWorld;
    peers_[to].ready = peers_[to].repair = false;
    peers_[to].snapshot = op_;

    std::vector<u8> all;
    Writer w(all);
    w.varint(op_);
    w.u16(world_);
    for (const PeerInfo& p : info_) {
        w.u8(u8(u8(p.phase) | p.silent << 2));
        w.varint(p.joined);
    }
    w.varint(COOP_MUT("ids_start_again") ? 0 : counters_[to]);
    w.varint(registry_.size());
    registry_.each([&](Record& r) {
        w.varint(r.id);
        w.u8(r.kind);
        w.u8(r.confirmed_owner);
        w.varint(r.epoch);
        write_content(w, r);
        r.base.dirty[to] = {};
    });
    const size_t part = std::min(kPart, link_.max_reliable() - 16);
    for (size_t at = 0; at < all.size(); at += part) {
        const bool last = at + part >= all.size();
        begin(last ? Op::Snapshot : Op::Part, kHost).blob(Bytes(all).subspan(at, std::min(part, all.size() - at)), part);
        post(to, last ? op_ : 0);
    }
}

void Host::send_digest() {
    const auto all = sums();
    Writer w = begin(Op::Digest, kHost);
    w.varint(u64(std::ranges::count_if(all, [](const Sum& s) { return s.count > 0; })));
    for (size_t kind = 0; kind < all.size(); kind++) {
        if (all[kind].count == 0) continue;
        w.u8(u8(kind));
        w.varint(all[kind].count);
        w.u64(all[kind].sum);
    }
    for (PeerId p = 1; p < kMaxPeers; p++)
        if (here(p)) post(p, 0);
}

}  // namespace coop::rep
