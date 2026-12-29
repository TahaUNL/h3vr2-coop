// Where each player comes out of a tube: beside the host's tube if there is room, else out of the same one, one
// after the other. The host decides, for everybody (docs/SCENES.md, 2).
#pragma once

#include <array>
#include <span>
#include <string_view>

#include "base/math.hpp"
#include "game/run/run_state.hpp"
#include "game/scene/port.hpp"

namespace coop::scene {

/// Seconds between two players who come out of the same tube.
inline constexpr double kTubeTurn = 1.2;

class PlacePlan {
public:
    /// `scene`: its reference id. What is known about the room beside its tubes is used from the first search on.
    void new_world(std::string_view scene);
    /// The host has come out of a tube with this exit; +z is the way out. Counts once per world.
    void anchor(const Pose& exit, double host_time);
    bool anchored() const { return anchored_; }
    struct Guest {
        rep::PeerId peer = rep::kNoPeer;
        bool in_world = false;
        Life life = Life::None;  // as he says. None: nothing is heard of him
    };
    /// Once per frame. Gives every guest a place and takes back those of players who are gone. A player keeps his place as long as
    /// he is there. Whoever has to share the host's tube gets his turn when he stands before it, in the world, and
    /// a new one each time that he is back from the dead. Nobody gets one while an enemy is in it. `awaited`: somebody else will be back in it from
    /// the dead in a moment, and comes before those who are new. True: something has changed.
    bool assign(std::span<const Guest> guests, double host_time, Port& port, bool awaited = false);
    /// The next turn in the host's tube, for the host himself. From when on it is his.
    double take_turn(double host_time);
    /// Somebody who shares the host's tube waits for it or is in it, or the last turn that was given is not over yet.
    bool somebody_comes(double host_time) const;

    const run::Places& places() const { return places_; }

private:
    static constexpr int kMostSpots = 7;

    void find_spots();
    /// Nobody else has it: `distance` to all other places, counted by `where`.
    bool free(Vec3 at, float distance, Pose run::Place::*where) const;
    /// Where the next one stands who shares the host's tube.
    Pose beside_the_tube(Port& port) const;

    std::string scene_;
    bool anchored_ = false;
    Pose anchor_;
    std::array<Pose, kMostSpots> spots_{};  // beside the anchor, the best first
    int spot_count_ = 0;
    double shared_from_ = 0;  // when the host's tube is free again
    bool wanted_ = false;     // by one of those who share it, as of the last assign()
    std::array<bool, size_t(rep::kMaxPeers)> turn_used_{};
    std::array<bool, size_t(rep::kMaxPeers)> no_room_{};  // looked for in vain, and nobody has gone since
    run::Places places_;
};

const run::Place* find_place(const run::Places&, rep::PeerId);

}  // namespace coop::scene
