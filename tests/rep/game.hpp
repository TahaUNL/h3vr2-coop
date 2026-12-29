// Random games on two to four machines, and what must hold in all of them. game.cpp says what that is.
//
// A game is a Setup: made from a seed, or cut down from one by shrink(). play() is a function of the Setup
// alone, so a failing one can be played again with a trace.
#pragma once

#include <array>
#include <memory>
#include <string>
#include <vector>

#include "memory_link.hpp"

namespace coop::rep {

/// How the machines of a game are connected.
class Wires {
public:
    virtual ~Wires() = default;
    /// The time moves on.
    virtual void at(double now) = 0;
    virtual void join(PeerId p) = 0;
    /// Null as long as he is not connected.
    virtual Link* link(PeerId p) = 0;
    /// The connection is gone; he does not come back by himself.
    virtual void lose(PeerId p) = 0;
    virtual void outage(PeerId p, double seconds) = 0;
    /// No more trouble from now on, except for the outages that go on already. Returns when they are over.
    virtual double calm() = 0;
    /// Nothing is on its way, except frames.
    virtual bool idle() const = 0;
    /// What the clock of this machine shows.
    virtual double clock(PeerId p, double now) const = 0;
    /// That clock stands still for so long. Only real sessions notice it.
    virtual void stands_still(PeerId, double) {}
    /// So wrong can a machine be about the host's time.
    virtual double clock_error() const { return 0.1; }
    /// Bytes that it has given to its network, with everything that is around them. 0: not counted.
    virtual double sent(PeerId) { return 0; }
};

enum class Do : u8 {
    Spawn, Despawn, State, Clear, Stream, Move, Claim, Give, Event,  // all
    Take, World,                                                     // the host: what others own; the next scene
    Join, Leave, Outage, Doubt,                                      // happens to a client
    Last = Doubt,
};

struct Action {
    double at;
    PeerId machine;
    Do what;
    u64 dice;  // decides the rest when it happens
};

struct Setup {
    u64 seed = 0;
    int players = 2;
    double seconds = 2;
    // the network
    Way ways[kMaxPeers];
    double rate[kMaxPeers] = {};  // bytes of frames per second to that peer; 0: no limit
    size_t max_unreliable = 1160;
    double clock_error = 0;
    // the machines
    double frame[kMaxPeers] = {};  // seconds
    double hitch = 0;              // share of the frames that take much longer
    double loading = 0;            // at most
    // what they do
    double denied = 0;             // share of the claims that the host's features refuse
    double reacts = 0;             // share of the callbacks in which a machine does something
    int crowd = 12;                // more things than this are not made
    std::vector<Action> actions;
};

struct Verdict {
    std::string problem;  // empty: all is well
    std::string trace;
    u64 operations = 0, refused = 0, events = 0, frames = 0;
};

Setup make_setup(u64 seed);
std::unique_ptr<Wires> memory_wires(const Setup& setup);
/// Real sessions over a simulated network.
std::unique_ptr<Wires> session_wires(const Setup& setup);
using MakeWires = std::unique_ptr<Wires> (*)(const Setup&);

Verdict play(const Setup& setup, MakeWires wires = memory_wires, bool trace = false);
/// A smaller setup that fails too.
Setup shrink(Setup setup, MakeWires wires = memory_wires);
std::string describe(const Setup& setup);

}  // namespace coop::rep
