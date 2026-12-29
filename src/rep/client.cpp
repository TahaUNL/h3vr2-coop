#include "rep/client.hpp"

#include <algorithm>

#include "base/log.hpp"
#include "base/mutation.hpp"

namespace coop::rep {

using wire::Ask;
using wire::Op;

namespace {
constexpr double kFirstRepairPause = 5, kLongestRepairPause = 20;  // seconds
}

Stats Client::stats() const {
    Stats s = Core::stats();
    s.requests_waiting = waiting_;
    return s;
}

// ---- requests

Writer Client::begin(Ask ask) {
    item_.clear();
    Writer w(item_);
    if (told_ != op_) {
        w.u8(u8(Ask::Seen));
        w.varint(op_);
        told_ = op_;
    }
    w.u8(u8(ask));
    return w;
}

void Client::ask(Ask what) {
    const bool counted = what <= Ask::Give;
    if (counted) {
        requests_++;
        waiting_++;
    }
    post(kHost, counted ? requests_ : 0);
}

void Client::created(Record& r) {
    Writer w = begin(Ask::Spawn);
    w.varint(r.id);
    w.u8(r.kind);
    write_content(w, r);
    ask(Ask::Spawn);
}

void Client::end(Record& r) {
    registry_.local(r).hidden = true;
    begin(Ask::Despawn).varint(r.id);
    ask(Ask::Despawn);
}

void Client::change(Record& r, std::span<const FieldValue> fields) {
    Writer w = begin(Ask::State);
    w.varint(r.id);
    wire::write(w, fields);
    ask(Ask::State);
    Local& l = registry_.local(r);
    for (const FieldValue& f : fields) l.fields.put(f.field, f.value).waiting++;
}

void Client::ask_to_move(Ask what, Group group, PeerId to, Bytes args) {
    EntityId ids[kMaxGroup];
    for (size_t i = 0; i < group.size(); i++) ids[i] = group[i]->id;
    Writer w = begin(what);
    if (what == Ask::Give) w.u8(to);
    wire::write(w, std::span<const EntityId>(ids, group.size()));
    w.blob(args, kMaxArgs);
    if (what == Ask::Give)
        for (const Record* r : group) write_streams(w, r->shown(), r->shown().written);
    ask(what);
    for (Record* r : group) {
        Local& l = registry_.local(*r);
        l.owner = to;
        l.owner_requests++;
        const bool first_claim = what == Ask::Claim && l.claims++ == 0;
        if (first_claim) l.ahead.copy(r->base, ++life_);
        r->refresh(self_);
        if (first_claim) mark(*r, l.ahead.written);
    }
}

bool Client::take(Group group, Bytes args) {
    ask_to_move(Ask::Claim, group, self_, args);
    return true;
}

void Client::pass(Group group, PeerId to, Bytes args) { ask_to_move(Ask::Give, group, to, args); }

void Client::say(const wire::Event& e) {
    Writer w = begin(Ask::Event);
    wire::write(w, clock_, e);
    ask(Ask::Event);
}

bool Client::world_ready(WorldId id) {
    if (ended_ || id == 0 || id != world_ || ready_) return false;
    ready_ = true;
    begin(Ask::Ready).u16(id);
    ask(Ask::Ready);
    return true;
}

void Client::send_ordered() {
    if (repair_ == Repair::Planned && now_ >= repair_at_ && in_world()) {
        repair_ = Repair::Asked;
        begin(Ask::Resync);
        ask(Ask::Resync);
    }
    send_posted(kHost);
}

// ---- what the host says

void Client::unreadable(PeerId, const char* what) {
    if (ended_) return;
    COOP_ERROR("rep: cannot read a %s of the host", what);
    link_.drop(kHost);
    on_ended();
}

void Client::repair(const char* why) {
    COOP_ERROR("rep: the registry is wrong at %u: %s", op_, why);
    if (repair_ != Repair::None) return;
    repair_ = Repair::Planned;
    repair_at_ = now_ + repair_pause_;
    repair_pause_ = std::clamp(2 * repair_pause_, kFirstRepairPause, kLongestRepairPause);
}

void Client::on_silent(PeerId p, bool silent) {
    info_[p].silent = silent;
    listener_.peer_silent(p, silent);
}

void Client::read_ordered(PeerId, Reader& r, u32 first) {
    OpNumber next = first;
    while (r.remaining() > 0 && !ended_) {
        const u8 head = r.u8();
        const Op op = Op(head & 15);
        const PeerId from = head >> 4;
        if (op > Op::Last || from >= kMaxPeers) return unreadable(from, "item");
        if (wire::has_number(op) && op != Op::Snapshot) {
            if (!in_world()) return unreadable(from, "operation before the snapshot");
            if (next != op_ + 1) repair("operations are missing");
            op_ = next++;
            has_applied_ = !COOP_MUT("tells_later");
            stats_.operations++;
            if (from == self_ && op <= Op::Refused && waiting_ > 0) waiting_--;
        }
        read_item(op, from, r);
        if (!r.ok()) return unreadable(from, "item");
        if (op == Op::Snapshot) next = op_ + 1;
    }
}

void Client::read_item(Op op, PeerId from, Reader& r) {
    switch (op) {
        case Op::Spawn: {
            const EntityId id = wire::new_id(r);
            const Kind kind = r.u8();
            Content c;
            read_content(r, c);
            if (!rules(kind)) r.fail();
            if (!r.ok()) return;
            Record* e = registry_.find(id);
            if (from == self_) {
                if (!e || e->confirmed) return repair("a creation that was not asked for");
                e->confirmed = true;
                e->epoch = op_;
                // Before now the host may not have known it.
                if (!COOP_MUT("early_values_forgotten")) mark(*e, e->shown().written);
                return;
            }
            if (e) return repair("an entity that is there already");
            e = &registry_.add(id, kind);
            e->owner = e->confirmed_owner = from;
            e->epoch = op_;
            e->confirmed = true;
            e->base.renew(++life_);
            fill(*e, c);
            return listener_.spawned(*e);
        }
        case Op::Despawn: {
            Record* e = registry_.find(wire::number<EntityId>(r));
            if (!r.ok()) return;
            return e ? apply_despawn(from, *e) : repair("the end of an unknown entity");
        }
        case Op::State: {
            Record* e = registry_.find(wire::number<EntityId>(r));
            FieldValue room[kMaxStateFields];
            const auto fields = wire::read(r, room);
            if (!r.ok()) return;
            return e ? apply_state(from, *e, fields) : repair("a change of an unknown entity");
        }
        case Op::Owner: return read_owner(from, r);
        case Op::Refused: return read_refusal(from, r);
        case Op::Joined:
            info_[from] = {PeerPhase::Loading, false, op_};
            return listener_.peer_joined(from);
        case Op::Left: return apply_left(from);
        case Op::Entered: info_[from].phase = PeerPhase::InWorld; return;
        case Op::Snapshot:
        case Op::Part: {
            const Bytes part = r.blob(link_.max_reliable());
            parts_.insert(parts_.end(), part.begin(), part.end());
            if (op == Op::Snapshot && r.ok()) read_snapshot();
            return;
        }
        case Op::World: {
            const WorldId id = r.u16();
            const double base = r.f64();
            const Bytes description = r.blob(kMaxDescription);
            if (!r.ok()) return;
            begin_world(id, description, base);
            ready_ = false;
            waiting_ = 0;
            parts_.clear();
            repair_ = Repair::None;
            return listener_.world_opened();
        }
        case Op::Event: {
            const wire::Event e = wire::read_event(r, clock_);
            if (r.ok()) tell(e);
            return;
        }
        case Op::Digest: return read_digest(r);
        case Op::Silent: {
            const bool silent = r.u8() != 0;
            info_[from].silent = silent;
            return listener_.peer_silent(from, silent);
        }
    }
}

void Client::read_owner(PeerId from, Reader& r) {
    const PeerId to = r.u8();
    EntityId room[kMaxGroup];
    const auto ids = wire::read(r, room);
    const Bytes args = r.blob(kMaxArgs);
    if (to >= kMaxPeers) r.fail();
    Handover all[kMaxGroup];
    size_t n = 0;
    for (EntityId id : ids) {
        StreamValue values[kMaxStreamFields];
        const auto streams = wire::read(r, clock_, values);
        if (!r.ok()) return;
        if (Record* e = registry_.find(id))
            all[n++] = change_owner(*e, from, to, streams);
        else
            repair("a new owner of an unknown entity");
    }
    announce(from, {all, n}, args);
}

void Client::read_refusal(PeerId from, Reader& r) {
    const wire::No reason = r.enumeration(wire::No::Last);
    EntityId room[kMaxGroup];
    const auto ids = wire::read(r, room);
    const Bytes args = r.blob(kMaxArgs);
    if (!r.ok() || from != self_) return;
    stats_.refused++;
    COOP_DEBUG("rep: the host has refused: %s (%zu)", wire::name(reason), ids.size());

    enum class Was : u8 { Gone, Shown, Hidden, NeverMade };
    Was was[kMaxGroup];
    Record* group[kMaxGroup];
    for (size_t i = 0; i < ids.size(); i++) {
        Record* e = group[i] = registry_.find(ids[i]);
        was[i] = !e ? Was::Gone : e->hidden() ? Was::Hidden : Was::Shown;
        if (!e) continue;
        if (e->confirmed) {
            forget_local(*e);
        } else {
            registry_.remove(*e);
            was[i] = was[i] == Was::Hidden ? Was::Gone : Was::NeverMade;
        }
    }
    const WorldId world = world_;
    Entity* others[kMaxGroup];
    size_t n = 0;
    for (size_t i = 0; i < ids.size() && world_ == world; i++) {
        if (was[i] == Was::NeverMade) listener_.despawned(*group[i]);
        if (was[i] == Was::Hidden && !group[i]->ended && !COOP_MUT("despawned_stays_hidden")) listener_.spawned(*group[i]);
    }
    for (size_t i = 0; i < ids.size(); i++)
        if (was[i] == Was::Shown && !group[i]->ended && !group[i]->hidden()) others[n++] = group[i];
    if (n > 0 && world_ == world) listener_.refused({others, n}, args);
}

bool Client::counts(const Record& r, PeerId, OpNumber op, u32) const {
    if (COOP_MUT("old_frames_count")) return in_world();
    return in_world() && op >= std::max(r.epoch, snapshot_);
}

Core::When Client::readable(PeerId, OpNumber op, u32) const {
    if (op > op_) return When::Later;
    return in_world() && op >= snapshot_ ? When::Now : When::Never;
}

// ---- snapshots

void Client::read_snapshot() {
    const std::vector<u8> all = std::move(parts_);
    parts_.clear();
    Reader r(all);
    const OpNumber number = wire::number<u32>(r);
    if (r.u16() != world_) r.fail();
    PeerInfo peers[kMaxPeers];
    for (PeerInfo& p : peers) {
        const u8 state = r.u8();
        p = {PeerPhase(state & 3), (state & 4) != 0, wire::number<u32>(r)};
    }
    const u32 counter = wire::number<u32>(r);
    const size_t count = r.count(kMaxEntities);
    if (!r.ok() || peers[self_].phase != PeerPhase::InWorld) return unreadable(kHost, "snapshot");

    const bool again = in_world();
    op_ = snapshot_ = number;
    has_applied_ = true;
    counter_ = std::max(counter_, counter);
    waiting_ = 0;

    // What is not in it ends; what is stays the same object for its feature.
    std::vector<Record*> found, gone, before;
    registry_.each([&](Record& e) {
        e.stale = true;
        before.push_back(&e);
    });
    Content c;
    for (size_t i = 0; i < count; i++) {
        const EntityId id = wire::new_id(r);
        const Kind kind = r.u8();
        const PeerId owner = r.u8();
        const Epoch epoch = wire::number<u32>(r);
        read_content(r, c);
        if (!r.ok() || !rules(kind) || owner >= kMaxPeers) return unreadable(kHost, "snapshot");
        Record* e = registry_.find(id);
        if (!e || e->hidden()) found.push_back(e ? e : e = &registry_.add(id, kind));
        forget_local(*e);
        // What we stream as the owner that we still are is newer than what the host has.
        if (owner != self_ || e->epoch != epoch) e->base.renew(++life_);
        e->stale = false;
        e->confirmed = true;
        e->confirmed_owner = owner;
        e->epoch = epoch;
        fill(*e, c);
        e->refresh(self_);
    }
    if (!r.done()) return unreadable(kHost, "snapshot");
    for (Record* e : before) {
        if (!e->stale) continue;
        if (!e->hidden()) gone.push_back(e);
        registry_.remove(*e);
    }
    const PeerInfo had[kMaxPeers] = {info_[0], info_[1], info_[2], info_[3]};
    for (PeerId p = 0; p < kMaxPeers; p++) {
        const bool silent = p == kHost ? info_[p].silent : peers[p].silent && p != self_;
        info_[p] = {peers[p].phase, silent, peers[p].joined};
    }
    audience_ = 1u << kHost;
    registry_.each([&](Record& e) {
        if (e.owner == self_) mark(e, e.base.written);
    });
    repair_ = Repair::None;
    if (again) stats_.resyncs++;

    for (Record* e : gone) listener_.despawned(*e);
    for (PeerId p = 1; p < kMaxPeers; p++) {
        if (p == self_ || had[p].joined == peers[p].joined) continue;
        if (had[p].phase != PeerPhase::Absent) listener_.peer_left(p);
        if (peers[p].phase != PeerPhase::Absent) listener_.peer_joined(p);
    }
    for (Record* e : found)
        if (!e->ended && !e->hidden()) listener_.spawned(*e);
    if (again) listener_.resynced();
}

void Client::read_digest(Reader& r) {
    std::array<Sum, 256> theirs{};
    for (size_t left = r.count(theirs.size()); left > 0; left--) {
        const Kind kind = r.u8();
        theirs[kind].count = wire::number<u32>(r);
        theirs[kind].sum = r.u64();
    }
    if (!r.ok() || !in_world() || COOP_MUT("digest_ignored")) return;
    const auto ours = sums();
    if (ours == theirs) {
        repair_pause_ = 0;
        return;
    }
    for (size_t kind = 0; kind < ours.size(); kind++)
        if (ours[kind] != theirs[kind])
            COOP_ERROR("rep: %s differ at %u: the host has %u, we have %u%s", kind == 0 ? "the peers" : rules(Kind(kind)) ? rules(Kind(kind))->name : "?",
                       op_, theirs[kind].count, ours[kind].count, theirs[kind].count == ours[kind].count ? ", with other contents" : "");
    repair("digest");
}

}  // namespace coop::rep
