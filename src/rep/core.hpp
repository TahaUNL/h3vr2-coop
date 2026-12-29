// What the host and a client have in common: the registry and how operations change it, streams, events.
// The host decides (host.hpp), a client expects and asks (client.hpp).
#pragma once

#include "rep/lane.hpp"
#include "rep/link.hpp"
#include "rep/record.hpp"
#include "rep/wire.hpp"

namespace coop::rep {

class Core : public Replicator, protected LinkListener {
public:
    Core(Link& link, Listener& listener, std::span<const KindRules> kinds);

    void receive(double now) final;
    void flush(double now) final;
    double host_time() const final { return host_now_; }
    bool network_tick() const final { return tick_; }
    Playback playback(PeerId sender) const final;

    WorldId world() const final { return world_; }
    Bytes world_description() const final { return description_; }
    PeerId self() const final { return self_; }
    PeerPhase phase(PeerId p) const final { return p < kMaxPeers ? info_[p].phase : PeerPhase::Absent; }
    bool silent(PeerId p) const final { return p < kMaxPeers && info_[p].silent; }

    Entity* find(EntityId id) const final { return shown(id); }
    EntityId spawn(Kind, Bytes info, std::span<const FieldValue> state, std::span<const FieldValue> stream) final;
    bool despawn(EntityId) final;
    bool set_state(EntityId, std::span<const FieldValue>) final;
    bool set_stream(EntityId, FieldId, Bytes, double sample_time) final;
    bool claim(std::span<const EntityId>, Bytes args) final;
    bool give(std::span<const EntityId>, PeerId to, Bytes args) final;
    bool send_event(EntityId about, EventKind, Bytes, Audience, Delivery) final;
    Stats stats() const override;

protected:
    using Group = std::span<Record* const>;

    // ---- what this machine does, after the checks that are the same for all
    virtual void created(Record& r) = 0;
    virtual void end(Record& r) = 0;
    virtual void change(Record& r, std::span<const FieldValue> fields) = 0;
    virtual bool take(Group group, Bytes args) = 0;
    virtual void pass(Group group, PeerId to, Bytes args) = 0;
    virtual void say(const wire::Event& e) = 0;  // an ordered event

    // ---- what comes in and goes out
    /// `first`: number of the first numbered item in the message.
    virtual void read_ordered(PeerId from, Reader& r, u32 first) = 0;
    /// A loose event has arrived in time.
    virtual void heard(PeerId from, wire::Event e) = 0;
    virtual void send_ordered() = 0;
    /// It has applied everything up to `op`.
    virtual void reported(PeerId from, OpNumber op) = 0;
    /// The values of `r` may go to `to` now.
    virtual bool may_send(const Record& r, PeerId to) const = 0;
    /// An entry about `r` in a frame of `from` counts. `op`, `requests`: from the frame's header.
    virtual bool counts(const Record& r, PeerId from, OpNumber op, u32 requests) const = 0;
    enum class When { Now, Later, Never };
    /// When a loose message with this header may be read.
    virtual When readable(PeerId from, OpNumber op, u32 requests) const = 0;
    /// It has sent something impossible: the code is wrong on one of the two sides.
    virtual void unreadable(PeerId from, const char* what) = 0;

    // ---- operations. op_ is their number already. First the registry changes, then come the callbacks
    void apply_despawn(PeerId from, Record& r);
    void apply_state(PeerId from, Record& r, std::span<const FieldValue> fields);
    struct Handover {
        Record* r;
        PeerId before;
        bool was_hidden;
        Mask changed;  // streams that others have changed under a claim of ours
    };
    /// One entity of a group; announce() follows for all. `values`: what the host has of its streams.
    Handover change_owner(Record& r, PeerId from, PeerId to, std::span<const StreamValue> values);
    void announce(PeerId from, std::span<const Handover> group, Bytes args);
    void apply_left(PeerId p);
    void begin_world(WorldId id, Bytes description, double time_base);
    void tell(const wire::Event& e);
    /// What this machine has done to it and not heard back about is void.
    void forget_local(Record& r);

    // ---- contents
    /// What an entity consists of, apart from id, kind and owner.
    struct Content {
        FieldValue state_room[kMaxStateFields];
        StreamValue stream_room[kMaxStreamFields];
        Bytes info;
        std::span<FieldValue> state;
        std::span<StreamValue> stream;
    };
    void write_content(Writer& w, const Record& r) const;
    void read_content(Reader& r, Content& c) const;
    static void fill(Record& r, const Content& c);
    void write_streams(Writer& w, const StreamSet& s, const Mask& slots) const;

    struct Sum {
        u32 count = 0;
        u64 sum = 0;
        friend bool operator==(const Sum&, const Sum&) = default;
    };
    /// Number of entities and sum of their digests per kind, as the host has confirmed them. In the place
    /// of kind 0: the peers.
    std::array<Sum, 256> sums();

    // ---- messages
    /// Puts item_ into the next ordered message for `to`. `number`: of the operation or request, 0: none.
    void post(PeerId to, u32 number);
    void send_posted(PeerId to);
    void post_loose(PeerId to, const wire::Event& e);
    /// Another machine is behind this number from now on.
    void reset_line(PeerId p);

    // ---- streams
    /// These values, as they can be read now, are to be sent (again).
    void mark(Record& r, const Mask& slots);
    /// Calls streamed() for these slots.
    void tell_streamed(Record& r, const Mask& changed);
    /// Who gets the values of `r` from this machine, as bits.
    u8 receivers(const Record& r) const {
        return self_ == kHost ? u8(audience_ & ~(1u << r.confirmed_owner)) : audience_;
    }

    const KindRules* rules(Kind kind) const { return kinds_[kind].known ? &kinds_[kind].rules : nullptr; }
    static bool fits(const KindRules& rules, Bytes info, std::span<const FieldValue> state);
    bool fits(const Record& r, std::span<const FieldValue> state) const;
    Record* shown(EntityId id) const {
        Record* r = registry_.find(id);
        return r && !r->hidden() ? r : nullptr;
    }
    bool here(PeerId p) const { return audience_ >> p & 1; }

    void on_ended() final;

    struct PeerInfo {
        PeerPhase phase = PeerPhase::Absent;
        bool silent = false;
        OpNumber joined = 0;  // tells players apart who had the same id one after the other
    };

    Link& link_;
    Listener& listener_;
    const PeerId self_;
    Registry registry_;
    PeerInfo info_[kMaxPeers];
    u8 audience_ = 0;   // the peers in the world that this machine sends to, as bits
    OpNumber op_ = 0;   // the last operation applied
    u32 requests_ = 0;  // made by this client so far
    u32 counter_ = 0;   // of the last id made here
    u32 life_ = 0;      // of the last stream set
    WorldId world_ = 0;
    std::vector<u8> description_;
    wire::Clock clock_;
    bool ended_ = false;
    // What the others have to hear at the next flush, if only in an empty frame.
    u8 news_ = 0;               // whose time has gone on, as bits: the own in a network tick, another's when he was heard
    bool has_applied_ = false;  // an operation: the host waits for that with the newest values
    double now_ = 0, host_now_ = 0, received_at_ = 0;
    std::vector<u8> item_;
    Stats stats_;

private:
    struct KindState {
        KindRules rules;
        bool known = false;
        double allowance = 0, filled_at = 0;
    };
    struct Line {
        std::vector<u8> posted;  // begins with the number of the first numbered item
        u32 first = 0;
        std::vector<u8> loose;
        Lane lane;
    };
    struct Held {
        PeerId from;
        OpNumber op;
        u32 requests;
        double until;
        std::vector<u8> events;
    };
    struct Waiting {
        Record* r;
        float score;
    };
    struct FrameWriter;

    void visit(Kind kind, void (*f)(void* context, Entity&), void* context) final;
    void on_message(PeerId from, Channel channel, Bytes message) final;
    std::span<Record*> look_up(std::span<const EntityId> ids, std::span<Record*> room) const;
    bool allowed_now(KindState& k);

    void read_frame(PeerId from, Reader& r);
    void read_loose(PeerId from, Reader& r);
    void read_events(PeerId from, Reader& r);
    void read_held();
    void send_loose(PeerId to);
    void send_frames(PeerId to);
    void lost(PeerId to, const Lane::Entry& e);
    void close_queue();

    std::array<KindState, 256> kinds_;
    Line lines_[kMaxPeers];
    PlaybackClock clocks_[kMaxPeers];
    std::vector<Held> held_;
    std::vector<Record*> queue_;    // those that may have something to send
    std::vector<Waiting> waiting_;  // those of them that have something for the receiver in question
    std::vector<Lane::Entry> entries_;
    std::vector<u8> frame_, copy_;
    bool started_ = false, tick_ = false;
    double next_tick_ = 0;
};

}  // namespace coop::rep
