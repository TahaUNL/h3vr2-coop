// The replicated registry: which things there are, who owns them and what is known about them. Every
// machine has one, and they all say the same. Which order is guaranteed and why: docs/REP-LAYER.md.
//
// Every frame: receive() → the features read, act and write → flush().
//
// What a client writes it can read back at once; the host answers later. If the answer is no, the
// registry goes back to what the host says and a callback asks to look again. So a feature needs one
// function only: make the game look like this entity. Callbacks say when to call it.
#pragma once

#include <memory>
#include <span>
#include <type_traits>

#include "rep/interp.hpp"
#include "rep/types.hpp"

namespace coop::rep {

class Link;

/// Read only, except `user`. A pointer to it stays valid until the first receive() after the entity
/// has ended.
struct Entity {
    EntityId id = kNoEntity;
    Kind kind = 0;
    PeerId owner = kNoPeer;  // who simulates it. Says us from the moment we claim it
    Epoch epoch = 0;
    bool confirmed = false;  // false: our own creation, and the host has not answered yet
    bool claiming = false;   // our claim is on its way, the host can still say no

    /// Given at creation, never changed.
    Bytes info() const;
    /// Empty: not set.
    Bytes state(FieldId) const;
    /// The newest value we have. Empty: none (yet).
    Bytes stream(FieldId) const;
    /// When its owner took the sample, in host time. 0 when there is none.
    double stream_time(FieldId) const;

    /// What the host has said last, without what this machine has done since and has not heard back about. When a world ends, or the host ends the session, that is
    /// void, and these two are the same for everybody. Not when a connection is lost: then he can have heard of it, and only his answer has not arrived.
    PeerId told_owner() const;
    Bytes told_state(FieldId) const;

    /// f(FieldId, Bytes) for every field that is set.
    template <class F>
    void each_state(F&& f) const {
        for (size_t i = 0; i < state_fields(); i++)
            if (FieldValue v = state_field(i); !v.value.empty()) f(v.field, v.value);
    }
    /// f(FieldId, Bytes, double time)
    template <class F>
    void each_stream(F&& f) const {
        for (size_t i = 0; i < stream_fields(); i++)
            if (FieldValue v = stream_field(i); !v.value.empty()) f(v.field, v.value, stream_time(v.field));
    }

    /// For the feature that shows it; null for a new entity.
    void* user = nullptr;

protected:
    Entity() = default;
    ~Entity() = default;
    Entity(const Entity&) = delete;
    Entity& operator=(const Entity&) = delete;

private:
    size_t state_fields() const;
    FieldValue state_field(size_t i) const;
    size_t stream_fields() const;
    FieldValue stream_field(size_t i) const;
};

/// What happens because of others. Callbacks come from inside receive(), each when the whole operation
/// is applied. They may call the Replicator (not receive() or flush()) and must not throw. What this
/// machine does itself causes none.
class Listener {
public:
    // ---- world
    /// A new world: the registry is empty, world_description() says where to go. Also on the host, from
    /// inside open_world(). Entities of the old world end without despawned().
    virtual void world_opened() {}
    /// The whole registry was replaced because it had gone wrong: look at everything again. Entities that
    /// go on keep their `user`.
    virtual void resynced() {}
    /// The session is over. The registry stays readable; every call that changes something returns false.
    virtual void ended() {}

    // ---- entities
    /// Made by somebody else, or found when we enter the world. Also when our own despawn() was refused.
    virtual void spawned(Entity&) {}
    /// Still readable, no longer found by find(). Also when our own creation was refused.
    virtual void despawned(Entity&) {}
    /// Somebody else has claimed it or passed it on (`args` are his), or its owner has left. Everything
    /// else about it can have changed too. `before` can be us.
    virtual void owner_changed(Entity&, PeerId before, Bytes args) { (void)before, (void)args; }
    virtual void state_changed(Entity&, FieldId) {}
    /// A newer value from the owner. Can also come for something that is ours since a moment ago: the last
    /// values of the owner before us, for fields that we have not written ourselves yet.
    virtual void streamed(Entity&, FieldId) {}
    /// The host has said no to a claim of ours (`args` are ours) or to another change. What we had done
    /// to these is undone: owner, state and streams can all be different from a moment ago.
    /// A claim that is granted changes nothing but `claiming`, so there is no callback for it.
    virtual void refused(std::span<Entity* const>, Bytes args) { (void)args; }
    /// `about` is null for an event without entity. `time`: host_time() of the sender when he sent it.
    virtual void event(Entity* about, EventKind, Bytes, PeerId from, double time) { (void)about, (void)from, (void)time; }

    // ---- peers. The host is there from the start and is not announced to clients.
    virtual void peer_joined(PeerId) {}
    /// After the entities he owned have ended or gone to the host.
    virtual void peer_left(PeerId) {}
    /// Nothing is heard from him (headset taken off), or he is back. Nothing of his changes.
    virtual void peer_silent(PeerId, bool silent) { (void)silent; }

    // ---- questions
    /// Host only: may `who` have these? Asked for every claim, also the host's own, when nothing else
    /// speaks against it. Only look, change nothing.
    virtual bool approve(PeerId who, std::span<Entity* const>, Bytes args) {
        (void)who, (void)args;
        return true;
    }
    /// From inside flush(), when not all streams fit: first goes what has the largest priority × seconds
    /// waited.
    virtual float priority(const Entity&, PeerId receiver) {
        (void)receiver;
        return 1;
    }

protected:
    ~Listener() = default;
};

/// Since the start, sent by this machine unless it says otherwise.
struct Stats {
    size_t entities = 0;         // now
    size_t requests_waiting = 0; // now: asked by this client and not answered
    u64 operations = 0;          // applied here
    u64 refused = 0;             // answers of the host that said no
    u64 resyncs = 0;             // must stay 0
    u64 ordered_bytes = 0;
    u64 loose_bytes = 0;
    u64 frame_bytes = 0;
    u64 frames = 0;              // sent: about 36 a second to everybody, also when nothing moves
    u64 frames_lost = 0;
    u64 values = 0;              // of streams, in these frames
};

/// A call that cannot be carried out returns false (or kNoEntity) and changes nothing: not the owner,
/// unknown entity, not in the world, too large, not allowed for this kind.
class Replicator {
public:
    /// Peer 0 of the link becomes the host. All three arguments must outlive the replicator.
    static std::unique_ptr<Replicator> create(Link&, Listener&, std::span<const KindRules>);
    virtual ~Replicator() = default;

    /// One lives for as long as a session, and each has another number: for a feature that was switched off meanwhile.
    const u32 serial = ++made_;

    // ---- frame. `now`: seconds of a clock of this machine that never goes back
    virtual void receive(double now) = 0;
    virtual void flush(double now) = 0;
    /// The clock that all machines share, as of the last receive(): the same for the whole frame, so what
    /// is sampled and what is sent as an event in one frame carries one time.
    virtual double host_time() const = 0;
    /// True about 36 times a second: the frames in which moving things are sampled and written.
    virtual bool network_tick() const = 0;
    /// Which moment of `sender` to show in this frame, for Track::at() and for events.
    virtual Playback playback(PeerId sender) const = 0;

    // ---- world
    /// Host only: ends the old world and starts a new one, everywhere. Entities can be created at once.
    virtual WorldId open_world(Bytes description) = 0;
    /// The scene of this world stands here. Host: from now on the others can enter. Client: asks to enter;
    /// the registry is filled one round trip later. False when a newer world has been opened meanwhile.
    virtual bool world_ready(WorldId) = 0;
    /// This machine can read, create and change things.
    virtual bool in_world() const = 0;
    virtual WorldId world() const = 0;
    virtual Bytes world_description() const = 0;

    // ---- peers
    virtual PeerId self() const = 0;
    /// On a client, what these two say about other clients is only up to date while it is in the world.
    virtual PeerPhase phase(PeerId) const = 0;
    virtual bool silent(PeerId) const = 0;
    /// Host only: the last operation that this player has reported. What became his by a later one he does not know to be his. Can be asked until peer_left(), also while his
    /// things are passed on.
    virtual OpNumber seen_by(PeerId) const { return 0; }

    // ---- reading
    virtual Entity* find(EntityId) const = 0;
    /// f(Entity&) for every entity of a kind. Entities can be created and ended meanwhile; new ones are
    /// not visited.
    template <class F>
    void each(Kind kind, F&& f) {
        using Function = std::remove_reference_t<F>;
        visit(kind, [](void* context, Entity& e) { (*static_cast<Function*>(context))(e); },
              const_cast<void*>(static_cast<const void*>(&f)));
    }

    // ---- changing
    /// Ours. All state fields appear together with it. `stream`: the first values, sampled now.
    virtual EntityId spawn(Kind, Bytes info, std::span<const FieldValue> state = {}, std::span<const FieldValue> stream = {}) = 0;
    /// Owner, or the host. Sets `user` to null; there is no callback here.
    virtual bool despawn(EntityId) = 0;
    /// Owner only. The fields arrive together. An empty value removes the field.
    virtual bool set_state(EntityId, std::span<const FieldValue>) = 0;
    bool set_state(EntityId id, FieldId field, Bytes value) {
        const FieldValue one{field, value};
        return set_state(id, {&one, 1});
    }
    /// Owner only. The others get the newest value, not every one; the last one always arrives. The same
    /// bytes again are no change and cost nothing. `sample_time`: usually host_time().
    virtual bool set_stream(EntityId, FieldId, Bytes, double sample_time) = 0;
    /// Become the owner of all of these or of none. Holds here at once. Also worth a call for something we
    /// own already when somebody else could be claiming it: it settles who was first. What we have just given
    /// away can be claimed again when the host has answered, one round trip later.
    virtual bool claim(std::span<const EntityId>, Bytes args = {}) = 0;
    /// Owner, or the host. Everything the giver has written until now, streams too, is there on every machine
    /// when it hears of the gift.
    virtual bool give(std::span<const EntityId>, PeerId to, Bytes args = {}) = 0;
    /// `about` can be kNoEntity. Not to ourselves: false when we are the owner or the one peer.
    virtual bool send_event(EntityId about, EventKind, Bytes, Audience, Delivery) = 0;

    virtual Stats stats() const = 0;

private:
    virtual void visit(Kind, void (*f)(void* context, Entity&), void* context) = 0;

    static inline u32 made_ = 0;
};

}  // namespace coop::rep
