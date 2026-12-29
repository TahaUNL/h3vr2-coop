// Reads how a live item looks. The only place that does: for the fields that the owner sends and for the first
// picture of a new ghost.
#pragma once

#include <span>
#include <string_view>
#include <vector>

#include "game/ghost/state.hpp"
#include "game/ghost/template.hpp"

namespace coop::ghost {

struct NodeNow {
    bool alive = false;     // false: destroyed, or it was never found
    bool attached = true;   // still below the transform below which the template has it
    bool active = true;     // its own switch
    Pose local;
    Vec3 scale{1, 1, 1};
};

/// Where a transform is, for one that has left its parent.
struct Whereabouts {
    Handle parent = 0;
    Pose local, world;
};

struct RendererNow {
    bool enabled = false;
    Asset mesh = 0, material = 0;
    float blend = 0;
};

struct StackNow {
    std::vector<Shell> shells;  // everything in it that the game would show, from the top
    bool enclosed = false;      // it is built into a gun or locked in one
    bool top_moves = false;     // the first round is being pushed in and is on its way to its seat
    Pose top;                   // where it is meanwhile, relative to the item
};

/// The questions of a Capture to the real object. Nodes and parts have the numbers of the template.
class LiveItem {
public:
    virtual void node(int index, NodeNow& out) = 0;
    /// kRoot: the item itself.
    virtual Whereabouts whereabouts(int node) = 0;
    /// Only for parts whose node is alive.
    virtual void renderer(int part, RendererNow& out) = 0;
    virtual std::string_view text(int part) = 0;
    /// Rounds that are shown for themselves, each always at the same place of the list. All are empty before the call.
    virtual void rounds(std::span<RoundState> out) = 0;
    virtual void stack(int index, StackNow& out) = 0;
    /// Where the first `count` rounds of a stack sit, relative to the magazine.
    virtual void seats(int stack, size_t count, std::vector<Pose>& out) = 0;
    /// Everything of the look except stacks and labels. It is empty before the call.
    virtual void look(LookState& out) = 0;

protected:
    ~LiveItem() = default;
};

/// One for each item that is watched.
class Capture {
public:
    /// The template must outlive it.
    explicit Capture(const Template& t);

    const GhostState& read(LiveItem& item);
    const GhostState& state() const { return state_; }
    /// In this moment the item throws a spent round out of this place of GhostState::rounds. read() is called now and then only, and
    /// on full automatic a gun fires, throws the case out and loads anew within one frame. So it is counted here, and the others see
    /// by the count that a case leaves (cases.hpp).
    void throws_out(int place, const RoundState& round);

    // Counted since the start; what it was about kept its last value.
    int not_finite = 0;     // poses that were no numbers
    int unknown_looks = 0;  // meshes and materials that are in none of the template's lists

private:
    void read_nodes(LiveItem& item);
    void read_part(LiveItem& item, size_t i);
    void read_stacks(LiveItem& item);

    const Template& template_;
    std::vector<bool> wanted_;     // by node: something that is followed is on or below it
    struct Found {
        bool alive = false;
        Placed place;
    };
    std::vector<Found> nodes_;
    GhostState state_;
    std::vector<std::vector<Shell>> contents_;  // by stack: everything that was in it when its seats were read
    std::array<Thrown, size_t(kMostRounds)> thrown_{};
    // Work memory.
    std::array<RoundState, size_t(kMostRounds)> before_;
    StackNow stack_;
    LookState look_;
};

/// How many rounds of a magazine there are to draw. Of one that is closed and sits in a gun nothing can be seen but the
/// next rounds, through the ejection port.
size_t drawn_rounds(const Template&, bool enclosed, size_t shown_by_game);

}  // namespace coop::ghost
