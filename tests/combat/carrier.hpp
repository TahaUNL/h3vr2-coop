// What carries the events of the battle from machine to machine.
#pragma once

#include <functional>
#include <vector>

#include "rep/types.hpp"

namespace coop::combat {

class Carrier {
public:
    virtual ~Carrier() = default;

    // Called from inside begin_frame().
    std::function<void(rep::PeerId me, rep::EntityId about, rep::EventKind, Bytes, rep::PeerId from, double time)> on_event;
    std::function<void(rep::PeerId me)> on_world;                   // a new world begins on this machine
    std::function<void(rep::PeerId me, rep::PeerId who)> on_left;   // `me` hears that somebody has left

    virtual double now() const = 0;
    /// Time passes, and everybody gets what has arrived.
    virtual void begin_frame(double dt) = 0;
    /// Everybody has written what he wants to send.
    virtual void end_frame() = 0;
    virtual bool network_tick(rep::PeerId me) const = 0;
    virtual double playback(rep::PeerId me, rep::PeerId of) const = 0;
    virtual bool send(rep::PeerId from, rep::EntityId about, rep::EventKind, Bytes, rep::Audience, rep::Delivery) = 0;

    /// This machine is where the host is, so that what it does counts.
    virtual bool present(rep::PeerId) const { return true; }
    /// `me` has heard of this thing.
    virtual bool knows(rep::PeerId me, rep::EntityId) const { (void)me; return true; }
    /// The host: this thing begins to exist, or ends.
    virtual void add(rep::EntityId, rep::Kind) {}
    virtual void remove(rep::EntityId) {}
};

}  // namespace coop::combat
