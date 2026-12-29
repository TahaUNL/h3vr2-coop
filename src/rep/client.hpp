// A client: does at once what its features want, asks the host for it, and goes back when he says no.
#pragma once

#include "rep/core.hpp"

namespace coop::rep {

class Client final : public Core {
public:
    using Core::Core;

    WorldId open_world(Bytes) override { return 0; }
    bool world_ready(WorldId id) override;
    bool in_world() const override { return info_[self_].phase == PeerPhase::InWorld && !ended_; }
    Stats stats() const override;

private:
    // Core
    void created(Record& r) override;
    void end(Record& r) override;
    void change(Record& r, std::span<const FieldValue> fields) override;
    bool take(Group group, Bytes args) override;
    void pass(Group group, PeerId to, Bytes args) override;
    void say(const wire::Event& e) override;
    void read_ordered(PeerId from, Reader& r, u32 first) override;
    void heard(PeerId, wire::Event e) override { tell(e); }
    void send_ordered() override;
    void reported(PeerId, OpNumber) override {}
    bool may_send(const Record& r, PeerId) const override { return r.owner == self_ && !r.hidden(); }
    bool counts(const Record& r, PeerId from, OpNumber op, u32 requests) const override;
    When readable(PeerId from, OpNumber op, u32 requests) const override;
    void unreadable(PeerId from, const char* what) override;

    // LinkListener
    void on_joined(PeerId) override {}
    void on_left(PeerId) override {}
    void on_silent(PeerId p, bool silent) override;

    // requests
    Writer begin(wire::Ask ask);
    void ask(wire::Ask what);  // item_ is complete
    void ask_to_move(wire::Ask what, Group group, PeerId to, Bytes args);

    // operations
    void read_item(wire::Op op, PeerId from, Reader& r);
    void read_owner(PeerId from, Reader& r);
    void read_refusal(PeerId from, Reader& r);
    void read_snapshot();
    void read_digest(Reader& r);
    /// The registry is not what the host has: get a new one.
    void repair(const char* why);

    size_t waiting_ = 0;       // requests without an answer
    OpNumber told_ = 0;        // the last operation we have named before a request
    OpNumber snapshot_ = 0;    // number of the last one
    bool ready_ = false;       // told the host that our scene stands
    std::vector<u8> parts_;    // of a snapshot
    enum class Repair { None, Planned, Asked } repair_ = Repair::None;
    double repair_at_ = 0, repair_pause_ = 0;
};

}  // namespace coop::rep
