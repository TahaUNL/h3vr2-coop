#include "game/world/moved.hpp"

#include <algorithm>
#include <cmath>

#include "base/log.hpp"
#include "base/mutation.hpp"
#include "game/applying.hpp"

namespace coop::world {

namespace {

constexpr float kOpen = 0.05f;        // of its way: the game takes the lid for open, and the loot appears
constexpr float kPushed = 0.03f;      // a lid that is so far from where it should be was pushed by something here
constexpr float kMoves = 0.0005f;     // less than this per frame is no movement
constexpr float kStep = 0.001f;       // smallest change that is streamed
constexpr double kStill = 0.3;        // seconds without movement: it lies still
constexpr double kDriveOn = 1;        // seconds that it is held in place after the last movement
constexpr double kClaimPause = 0.5;   // after a refusal
constexpr float kNear = 10;           // metres from my head: looked at in every frame
constexpr u32 kSeldom = 16;           // the others: once in so many frames
constexpr double kAwake = 2;          // seconds after something has happened to it
constexpr float kFastest = 8;         // ways per second: catching up after a late start does not look like a jump

}  // namespace

// ---- entities

Moved::Handle& Moved::add(int number, rep::Entity& e, Vec3 at, bool crate) {
    Handle h;
    h.number = number;
    h.entity = e.id;
    h.at = at;
    h.crate = crate;
    handles_.push_back(h);
    e.user = reinterpret_cast<void*>(uintptr_t(number) + 1);
    return handles_.back();
}

Moved::Handle* Moved::of(const rep::Entity& e) {
    for (Handle& h : handles_)
        if (h.entity == e.id) return &h;
    return nullptr;
}

const Moved::Handle* Moved::find(int number) const {
    for (const Handle& h : handles_)
        if (h.number == number) return &h;
    return nullptr;
}

void Moved::host(rep::Replicator& registry, const std::vector<Lever>& levers, const std::vector<int>& crates) {
    leave(true, true);
    registry_ = &registry;
    host_ = true;
    const auto begin = [&](int number, rep::EntityId id, Vec3 at, bool crate) {
        rep::Entity* e = registry_->find(id);
        if (!e) return;
        Handle& h = add(number, *e, at, crate);
        h.there = true;
        h.last = hands_.where(number);
        h.said = {.latches = crate ? hands_.latches(number) : u8(0), .opened = crate && h.last > kOpen, .where = place(h.last)};
        h.sent = h.said.where;
        h.loot_out = h.said.opened;
        registry_->set_state(id, state_field(h), Small(h.said));
    };
    for (const Lever& l : levers) begin(l.thing, l.entity, l.at, false);
    for (int number : crates) {
        const CrateInfo info = crates_.crate(number);
        begin(number, registry_->spawn(game::kCrate, Small(info)), info.at.p, true);
    }
}

void Moved::guest(rep::Replicator& registry, int first_crate) {
    leave(true, true);
    registry_ = &registry;
    host_ = false;
    next_crate_ = first_crate;
}

void Moved::leave(bool standing, bool stays) {
    for (Handle& h : handles_) {
        if (standing && h.driven && !COOP_MUT("borrowed_things_are_kept")) hands_.release(h.number);
        if (h.crate && !host_) left_.push_back(h.number);
    }
    if (standing && stays && !COOP_MUT("crates_are_left_over")) {
        for (int number : left_) crates_.remove(number);
        left_.clear();
    }
    handles_.clear();
    registry_ = nullptr;
}

void Moved::repaired() {
    for (size_t i = 0; i < handles_.size();) {
        Handle& h = handles_[i];
        if (registry_->find(h.entity)) {
            h.track.clear();
            i++;
            continue;
        }
        if (h.driven) hands_.release(h.number);
        if (h.crate && !host_) crates_.remove(h.number);
        handles_.erase(handles_.begin() + std::ptrdiff_t(i));
    }
}

void Moved::attach_lever(int thing, Vec3 at, rep::Entity& e) {
    if (!of(e)) add(thing, e, at, false).there = true;
    owner_changed(e);
}

void Moved::attach_crate(rep::Entity& e) {
    CrateInfo info;
    if (!read(e.info(), info)) {
        COOP_WARN("world: a crate that cannot be read");
        return;
    }
    if (!of(e)) {
        const int number = next_crate_++;
        add(number, e, info.at.p, true);
        crates_.build(number, info);
    }
    owner_changed(e);
}

void Moved::detach(rep::Entity& e) {
    const Handle* h = of(e);
    if (!h) return;
    if (h->driven) hands_.release(h->number);
    if (h->crate && !host_) crates_.remove(h->number);
    handles_.erase(handles_.begin() + (h - handles_.data()));
}

void Moved::state_changed(const rep::Entity& e) {
    Handle* h = of(e);
    if (!h) return;
    h->news = true;
    if (Hand said; read(e.state(state_field(*h)), said)) h->said = said;
}

void Moved::hear(Handle& h, const rep::Entity& e) {
    h.news = true;
    Reader r(e.stream(stream_field(h)));
    const u16 at = u16(r.varint());
    if (!r.done()) return;
    // It has been moved elsewhere before it was mine: that is what the others have of it now, and own() says where it really is.
    if (h.was_ours && !COOP_MUT("two_at_one_lid")) h.sent = at;
    h.track.push(e.stream_time(stream_field(h)), {where(at)});
}

void Moved::streamed(const rep::Entity& e, rep::FieldId field) {
    if (Handle* h = of(e); h && field == stream_field(*h)) hear(*h, e);
}

/// Everything about it can be different.
void Moved::owner_changed(const rep::Entity& e) {
    if (Handle* h = of(e)) {
        h->track.clear();
        hear(*h, e);
        state_changed(e);
    }
}

bool Moved::approve(rep::PeerId who, const rep::Entity& e) const {
    if (e.owner == who || registry_->silent(e.owner) || COOP_MUT("hands_take_from_hands")) return true;
    for (const Handle& h : handles_)
        if (h.entity == e.id) {
            Hand said;
            return !read(e.state(state_field(h)), said) || !said.held;
        }
    return false;
}

// ---- showing what others do

/// Where it has to be on this machine now. What it says about its place comes only when it lies still: until then that is the place
/// from which it was taken. The stream has the last movement too.
float Moved::wanted(Handle& h, const rep::Entity& e) {
    const rep::Playback now = registry_->playback(e.owner);
    if (!h.track.empty() && (!COOP_MUT("lids_go_back_first") || h.said.held || !h.track.settled(now))) return h.track.at(now).at;
    // In somebody's hand, and nothing has been heard of it yet: it stays where it was.
    return h.said.held ? h.shown : where(h.said.where);
}

void Moved::update(double now, float dt, bool black) {
    now_ = now;
    if (!registry_) return;
    for (Handle& h : handles_) {
        if (h.news) h.awake_until = now + kAwake;
        h.news = false;
        // One that is not where it should be is seen by late() first: it can have been moved here.
        if (rests(h) && !COOP_MUT("pushes_are_undone")) continue;
        const rep::Entity* e = registry_->find(h.entity);
        if (!e) continue;
        if (!h.there) {
            if (!crates_.built(h.number)) continue;
            h.there = true;
            h.shown = hands_.where(h.number);
        }
        if (h.crate && (h.said.latches & ~hands_.latches(h.number)) != 0) {
            const game::Applying applying;
            hands_.open_latches(h.number, h.said.latches, black);
        }
        if (e->owner != registry_->self()) {
            if (!h.driven) h.shown = hands_.where(h.number);
            float at = h.due = wanted(h, *e);
            const bool moves = h.said.held || std::fabs(at - h.shown) > (h.driven ? kStep : kPushed);
            if (moves) h.still_since = now;
            if (moves || h.driven) {
                h.driven = true;
                if (!black) at = h.shown + clamp(at - h.shown, -kFastest * dt, kFastest * dt);
                h.shown = at;
                const game::Applying applying;
                hands_.drive(h.number, at);
                if (now - h.still_since > kDriveOn) {
                    hands_.release(h.number);
                    h.driven = false;
                }
            }
        }
        if (host_ && h.crate && h.said.opened && !h.loot_out) {
            h.loot_out = true;
            crates_.put_out_loot(h.number);
        }
    }
}

// ---- what our player does

/// It is ours: say where it is until it lies still.
void Moved::own(Handle& h, rep::Entity& e, bool held) {
    if (h.driven) {
        hands_.release(h.number);
        h.driven = false;
    }
    const float at = hands_.where(h.number);
    if (!h.was_ours) {
        Reader r(e.stream(stream_field(h)));
        const u16 before = u16(r.varint());
        h.sent = r.done() ? before : h.said.where;
    }
    if (!h.was_ours || held || std::fabs(at - h.last) > kMoves) {
        h.still_since = now_;
        h.awake_until = now_ + kAwake;
    }
    h.last = at;
    if (registry_->network_tick() && std::fabs(at - where(h.sent)) > kStep) {
        h.sent = place(at);
        registry_->set_stream(e.id, stream_field(h), Small(u64(h.sent)), registry_->host_time());
    }

    Hand say = h.said;
    say.held = held;
    if (h.crate) {
        say.latches |= hands_.latches(h.number);
        say.opened |= at > kOpen;
    }
    if (!held && now_ - h.still_since > kStill && std::fabs(at - where(say.where)) > kStep) say.where = place(at);
    if (say == h.said || !registry_->set_state(e.id, state_field(h), Small(say))) return;
    h.said = say;
}

void Moved::late(double now, Vec3 head) {
    now_ = now;
    frame_++;
    if (!registry_) return;
    for (Handle& h : handles_) {
        if (rests(h) && distance_sq(h.at, head) > kNear * kNear && (frame_ + h.entity) % kSeldom != 0) continue;
        rep::Entity* e = registry_->find(h.entity);
        if (!e || !h.there) continue;
        bool held = hands_.held(h.number);
        bool ours = e->owner == registry_->self();
        if (!held) h.hand_off = false;
        // Somebody else was faster, or the host has said no, or somebody holds it already.
        if (!ours && (h.was_ours || (h.said.held && !registry_->silent(e->owner)))) {
            h.hand_off = held;
            h.not_before = now + kClaimPause;
        }
        if (h.hand_off) {
            hands_.open_hand(h.number);
            held = false;
        }
        if (!ours) {
            const bool unlatched = h.crate && (hands_.latches(h.number) & ~h.said.latches) != 0;
            const float due = COOP_MUT("sinking_lids_were_pushed") ? where(h.said.where) : h.due;
            const bool pushed = h.crate && !h.driven && !h.said.held && std::fabs(hands_.where(h.number) - due) > kPushed;
            if (held || unlatched || pushed) h.awake_until = now + kAwake;
            if ((held || ((unlatched || pushed) && now >= h.not_before)) && registry_->claim({&h.entity, 1})) ours = true;
        }
        if (ours) own(h, *e, held);
        h.was_ours = ours;
    }
}

bool Moved::complete() const {
    return std::all_of(handles_.begin(), handles_.end(), [](const Handle& h) { return h.there; });
}

bool Moved::at_rest() const {
    return std::none_of(handles_.begin(), handles_.end(), [&](const Handle& h) { return h.said.held || h.driven || now_ - h.still_since < kDriveOn + 0.5; });
}

}  // namespace coop::world
