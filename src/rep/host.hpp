// The host: gives every change its number, judges what the clients ask for, makes snapshots.
#pragma once

#include "rep/core.hpp"

namespace coop::rep {

class Host final : public Core {
public:
    using Core::Core;

    WorldId open_world(Bytes description) override;
    bool world_ready(WorldId id) override;
    bool in_world() const override { return world_ != 0 && !ended_; }
    OpNumber seen_by(PeerId p) const override { return p < kMaxPeers ? peers_[p].seen : 0; }

private:
    struct Peer {
        bool ready = false;       // its scene of this world stands
        bool repair = false;      // it has found its registry to be wrong
        bool thrown_out = false;
        OpNumber snapshot = 0;    // number of the last one made for it
        OpNumber seen = 0;        // the last operation it has reported
        OpNumber asks_from = 0;   // the last operation it had seen when it made the request that is read now
        u32 handled = 0;          // requests
    };

    // Core
    void created(Record& r) override { add(kHost, r); }
    void end(Record& r) override;
    void change(Record& r, std::span<const FieldValue> fields) override { set(kHost, r, fields); }
    bool take(Group group, Bytes args) override;
    void pass(Group group, PeerId to, Bytes args) override { move(kHost, to, group, args); }
    void say(const wire::Event& e) override { pass_on(e, Delivery::Ordered); }
    void read_ordered(PeerId from, Reader& r, u32 first) override;
    void heard(PeerId from, wire::Event e) override;
    void send_ordered() override;
    void reported(PeerId from, OpNumber op) override;
    bool may_send(const Record& r, PeerId to) const override;
    bool counts(const Record& r, PeerId from, OpNumber op, u32 requests) const override;
    When readable(PeerId from, OpNumber op, u32 requests) const override;
    void unreadable(PeerId from, const char* what) override;

    // LinkListener
    void on_joined(PeerId p) override;
    void on_left(PeerId p) override;
    void on_silent(PeerId p, bool silent) override;

    // operations: number them, tell everybody, apply them
    Writer begin(wire::Op op, PeerId from);
    void publish();
    void add(PeerId from, Record& r);
    void set(PeerId from, Record& r, std::span<const FieldValue> fields);
    void move(PeerId from, PeerId to, Group group, Bytes args, u32 request = 0);
    void remove(PeerId from, Record& r);

    // requests
    void read_request(PeerId from, wire::Ask ask, Reader& r);
    void asked_to_spawn(PeerId from, Reader& r);
    void asked_to_move(PeerId from, bool claim, Reader& r);
    bool counted(PeerId from);
    bool alive(PeerId from, const Record& r) const;
    void refuse(PeerId from, wire::No reason, std::span<const EntityId> ids, Bytes args = {});

    void pass_on(const wire::Event& e, Delivery how);
    void send_world(PeerId to);
    void send_snapshot(PeerId to);
    void send_digest();

    Peer peers_[kMaxPeers];
    u32 counters_[kMaxPeers] = {};  // of the last id that each peer id has made in this session
    bool ready_ = false;
    double next_digest_ = 0;
};

}  // namespace coop::rep
