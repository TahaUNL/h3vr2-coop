// How an item looks at one moment: everything that a ghost has to show, as plain data. Capture reads it from a live
// item, the fields carry it to the others, a Picture draws it.
#pragma once

#include <array>
#include <optional>
#include <string>
#include <vector>

#include "base/math.hpp"
#include "base/mutation.hpp"
#include "game/ghost/template.hpp"

namespace coop::ghost {

/// Number of an item definition, content::Index.
using Item = u16;
inline constexpr Item kNoItem = 0xFFFF;

struct PartState {
    bool visible = false;  // everything else counts only while it is visible
    Pose pose;             // relative to the item
    Vec3 scale{1, 1, 1};
    u16 mesh = kUnknown;   // of the template's lists; kUnknown: keep what is shown
    u16 material = kUnknown;
    float blend = 0;
    friend bool operator==(const PartState&, const PartState&) = default;
};

/// The spent rounds that a bolt has thrown out here, counted, and the last one of them. Of a stream the others get the newest value and
/// not every one; what has been counted cannot be missed.
struct Thrown {
    u8 count = 0;         // 0: none yet. Then 1 to 63, and from there back to 1
    Item type = kNoItem;
    Pose from;            // relative to the item
    friend bool operator==(const Thrown&, const Thrown&) = default;
};
inline constexpr int kThrownRound = 63;
/// How many it were between these two counts. More than half the round is a step back: whoever has just taken the gun out of a firing hand goes on from what
/// he knows, and the others have heard of one or two more. The quickest gun needs two seconds for half of it.
inline int thrown_since(u8 before, u8 now) {
    const int more = now == 0 ? 0 : before == 0 ? now : (now - before + kThrownRound) % kThrownRound;
    return more <= kThrownRound / 2 || COOP_MUT("a_step_back_is_a_burst") ? more : 0;
}
inline u8 thrown_more(u8 count, int more) { return count == 0 && more == 0 ? u8(0) : u8((count + kThrownRound - 1 + more) % kThrownRound + 1); }

/// A round that is shown for itself: in a chamber, on the bolt, in a clip.
struct RoundState {
    Item type = kNoItem;  // kNoItem: nothing there, and `fired` and `pose` do not count
    bool fired = false;
    Pose pose;            // relative to the item
    Thrown thrown;
    friend bool operator==(const RoundState&, const RoundState&) = default;
};

/// A round in a magazine.
struct Shell {
    Item type = kNoItem;
    bool fired = false;
    friend bool operator==(const Shell&, const Shell&) = default;
};

/// What can be seen of the rounds in one magazine.
struct Stack {
    std::vector<Shell> shells;  // from the top
    bool top_moves = false;     // the first one is being pushed in and shown as a RoundState meanwhile
    friend bool operator==(const Stack&, const Stack&) = default;
};
/// Where they sit.
struct Seats {
    Pose mount;               // the magazine, relative to the item
    std::vector<Pose> poses;  // one per shell, relative to the magazine
    friend bool operator==(const Seats&, const Seats&) = default;
};

/// The reticle of a reflex sight. The two vectors are the finished numbers for its shader.
struct Sight {
    u8 reticle = 0, color = 0, intensity = 0;
    Vec4 place, edge;
    friend bool operator==(const Sight&, const Sight&) = default;
};

struct Label {
    u8 part = 0;
    std::string text;
    friend bool operator==(const Label&, const Label&) = default;
};

/// The picture on a box of the store.
struct Decal {
    Item contents = kNoItem;
    Vec4 place;
    friend bool operator==(const Decal&, const Decal&) = default;
};

/// What changes in steps and not all the time.
struct LookState {
    bool laser = false;
    bool activated = false;  // a grenade that counts down
    std::vector<Stack> stacks;
    std::optional<Sight> sight;
    std::vector<Label> labels;
    std::string flag;        // reference id of the flag it shows
    std::optional<Decal> decal;
    friend bool operator==(const LookState&, const LookState&) = default;

    /// Nothing that anybody would have to be told.
    bool plain() const {
        if (laser || activated || sight || decal || !labels.empty() || !flag.empty()) return false;
        for (const Stack& s : stacks)
            if (!s.shells.empty()) return false;
        return true;
    }
};

struct GhostState {
    std::vector<PartState> parts;  // by part
    std::array<RoundState, size_t(kMostRounds)> rounds;
    LookState look;
    std::vector<Seats> seats;      // by stack
    friend bool operator==(const GhostState&, const GhostState&) = default;
};

inline PartState rest_of(const Part& p) { return {p.visible, p.rest, p.rest_scale, p.mesh, p.material, p.blend}; }

/// The item as it is in its prefab.
inline void make_rest(const Template& t, GhostState& state) {
    state.parts.clear();
    for (const Part& p : t.parts) state.parts.push_back(rest_of(p));
    state.rounds.fill({});
    state.look = {};
    state.look.stacks.resize(t.stacks.size());
    state.seats.assign(t.stacks.size(), {});
}

}  // namespace coop::ghost
