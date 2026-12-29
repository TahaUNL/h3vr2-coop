// The gate in front of the exit, with several players. The game runs it for the player in front of the
// screen: he walks in, the front door closes behind him, he loses what he carries, the back door opens. Here
// every machine does that for its own player, the two doors are doors like all others (props.hpp), and the
// registry says who is inside and who is being cleaned.
//
// - The front door does not open while somebody is being cleaned or is on his way out. Who only stands
//   around does not lock out the others for ever.
// - Nobody is left behind closed doors: whoever is inside while both are shut is cleaned (again).
// - Who comes in together is cleaned together.
#pragma once

#include <array>
#include <vector>

#include "game/world/port.hpp"
#include "game/world/props.hpp"

namespace coop::world {

class Airlocks {
public:
    Airlocks(AirlockPort& port, Props& props) : port_(port), props_(props) {}

    /// The level stands, and `props` knows its things.
    void set_level();
    void clear() {
        gates_.clear();
        past_ = false;
    }
    void begin(rep::PeerId self);

    /// For Props::own_part.
    u64 my_part(int airlock) const;
    /// For Props::may: a wish of `who` for a door. True for doors that belong to no airlock.
    bool may(int door, int which, u64 value, rep::PeerId who, double now) const;
    /// May this player open the front door now? Asked by the hook on its button too.
    bool may_open(int airlock, rep::PeerId who, double now) const;
    /// My player has gone out by the back door of one and has not been anywhere else since.
    bool past() const { return past_; }

    /// `head`: of my player.
    void update(double now, Vec3 head);

private:
    struct Gate {
        int thing = -1;
        AirlockPort::Doors doors;
        u64 known = 0;  // everybody's bits, as of the last update
        std::array<double, size_t(rep::kMaxPeers)> came{}, cleaned{};
        bool front_open = false;
        double shut_since = 0;
        bool shut = false;
        bool me_inside = false;
    };
    static u64 bits(u64 all, rep::PeerId p) { return (all & part_of(p, airlock::kBits)) >> (airlock::kBits * p); }
    bool blocks(const Gate&, rep::PeerId, double now) const;
    bool is_open(int door) const;

    AirlockPort& port_;
    Props& props_;
    rep::PeerId self_ = rep::kHost;
    bool past_ = false;
    Vec3 head_;
    std::vector<Gate> gates_;
};

}  // namespace coop::world
