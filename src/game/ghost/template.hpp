// What a ghost knows about the prefab of its item. Plain data, read once per prefab and the same on every machine,
// because the prefab is the same: a part has one number for everybody.
#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "base/math.hpp"
#include "base/types.hpp"
#include "game/ghost/fields.hpp"

namespace coop::ghost {

/// A transform of the game, as whoever reads it names it. 0: none.
using Handle = std::uintptr_t;
/// A mesh or a material of the game. All that is known here is whether two are the same. 0: none.
using Asset = std::uintptr_t;

/// In place of a number in a list of meshes or materials: none of them.
inline constexpr u16 kUnknown = 0xFFFF;
/// In place of the number of a node: the item's own object.
inline constexpr i16 kRoot = -1;

/// Where something is, relative to the item.
struct Placed {
    Pose pose;
    Vec3 scale{1, 1, 1};
    bool active = true;  // it and all above it are switched on; the item's own switch does not count
};
/// What is at `local` in something that is placed there. As in Unity, as long as nothing is sheared; no item is.
Placed below(const Placed& parent, const Pose& local, Vec3 scale, bool active);

enum class PartKind : u8 {
    Mesh,
    Skinned,    // has a blend shape instead of bones
    Text,
    Anchor,     // nothing to see, but others ask where it is: a muzzle
    Line,       // of a laser; its length and the dot are found out by every machine itself
    Dot,
    Particles,
    Never,      // for the user's own eyes, or never of use
};
/// Whether its place and visibility are watched and sent.
constexpr bool followed(PartKind kind) { return kind <= PartKind::Anchor; }

/// A transform between the item's object and a part.
struct Node {
    i16 parent = kRoot;  // always a smaller number than its own
    std::string name;
    u16 ordinal = 0;     // how many children of the same parent with the same name come before it
    Pose local;          // in the prefab
    Vec3 scale{1, 1, 1};
    bool active = true;
};

struct Part {
    PartKind kind = PartKind::Mesh;
    i16 node = kRoot;
    bool enabled = true;         // the renderer's own switch
    bool own_material = false;   // the game gives every copy of the item a material of its own here: not compared
    bool dangling = false;       // swings by itself, hardly ever at rest
    u16 mesh = kUnknown;         // numbers in Template::meshes and materials
    u16 material = kUnknown;
    float blend = 0;             // weight of the blend shape, 0 to 100
    // Follows from the nodes:
    Pose rest;
    Vec3 rest_scale{1, 1, 1};
    bool visible = false;
};

/// A hard part of something that is worn: what is below `node` hangs on a link of the body.
struct Attach {
    i16 node = kRoot;
    u8 link = 0;
};

struct Laser {
    int line = -1, dot = -1;  // parts; -1: this item has no laser
    float range = 500;
    float width = 0;          // of the line where it starts
};

struct Template {
    std::vector<Node> nodes;
    std::vector<Part> parts;  // the renderers in the order of the prefab, then the muzzles
    int muzzles = 0;          // the last parts are the muzzles, by barrel
    std::vector<Asset> meshes, materials;  // everything that a part can be given while the item is used
    std::vector<i16> stacks;  // nodes of its magazines
    std::vector<i16> movers;  // nodes that a component of the item names: found that way when they are not in their place
    bool see_through = false;  // one can see the rounds inside
    Laser laser;
    std::vector<Attach> attaches;

    int muzzle(int barrel) const { return barrel >= 0 && barrel < muzzles ? int(parts.size()) - muzzles + barrel : -1; }
};

/// What there is to see of a hard part, relative to its object: that one lies exactly in the link when it is worn, wherever
/// it is in the prefab.
struct Piece {
    int part = 0;
    Pose pose;
    Vec3 scale{1, 1, 1};
};
std::vector<Piece> pieces_of(const Template&, const Attach&);

/// Number of an asset in such a list, the first one if it is there twice.
u16 number_of(const std::vector<Asset>& list, Asset asset);

// ---- reading a prefab

/// Reads transforms, of a prefab or of a live object.
class Tree {
public:
    virtual Handle parent(Handle) = 0;  // 0: none
    virtual int children(Handle) = 0;
    virtual Handle child(Handle, int index) = 0;
    virtual std::string name(Handle) = 0;
    virtual void read(Handle, Pose& local, Vec3& scale, bool& active) = 0;

protected:
    ~Tree() = default;
};

/// What the components of a prefab say. Lists whose order counts are in an order that is the same everywhere.
struct Findings {
    struct Renderer {
        Handle at = 0;
        PartKind kind = PartKind::Mesh;
        bool enabled = true;
        bool own_material = false;
        Asset mesh = 0, material = 0;
        float blend = 0;
    };
    std::vector<Renderer> renderers;     // all of them, switched on or not, as GetComponentsInChildren gives them
    std::vector<Handle> muzzles;         // by barrel
    std::vector<Handle> private_below;   // what is on or below these is Never (except texts)
    std::vector<Handle> dangling_below;
    std::vector<Handle> stacks;          // objects of its magazines
    std::vector<Handle> movers;          // 0 where the component names nothing
    std::vector<Asset> meshes, materials;  // what components can give to a renderer
    bool see_through = false;
    float laser_range = 500, laser_width = 0;
    std::vector<std::pair<Handle, u8>> attaches;  // object and link
};

Template describe(Tree&, Handle root, const Findings&);

/// Finds the nodes in a live item; 0 for one that is not there. By names, because the numbers of children change
/// when parts leave the item. `movers`: what its components name now, in the order of Template::movers; 0: destroyed.
std::vector<Handle> find_nodes(const Template&, Tree&, Handle root, std::span<const Handle> movers = {});

}  // namespace coop::ghost
