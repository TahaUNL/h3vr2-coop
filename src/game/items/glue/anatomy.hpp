// What an item has inside that has to be handled together with it, and what moves as one piece with it. For rails.* and
// holding.*.
#pragma once

#include <unordered_map>
#include <utility>
#include <vector>

#include "game/items/glue/things.hpp"

namespace game {
struct Bag;
struct CompoundRigidbody;
struct GridStorage;
struct MeleeBlade;
struct MultiGrabInstance;
struct Pocket;
struct Rigidbody;
struct Round;
struct SosigWearable;
struct Stickable;
struct StoreBox;
struct Throwable;
struct VirtualJoint;
}  // namespace game

namespace coop::items {

/// Looked up once per item, and what the first item of a definition does not have is not looked for in the next one.
struct Anatomy {
    il2::Handle<::game::VirtualJoint> joint;  // between a gun and its open barrel; switched off while it is closed
    il2::Handle<::game::Rigidbody> plain;          // of an item without a VirtualRigidbody
    il2::Handle<::game::Throwable> throwable;
    /// Racks of steel plates: the body is not on the root of the item, so carrying it leaves the root behind. This part has
    /// it, and `stood` is where it belongs in the item.
    il2::Handle<::game::Transform> stand;
    Pose stood;
    std::vector<il2::Handle<::game::Pocket>> pockets;
    std::vector<il2::Handle<::game::GridStorage>> grids;
    std::vector<il2::Handle<::game::MeleeBlade>> blades;
    il2::Handle<::game::Round> round;
    il2::Handle<::game::Stickable> stickable;
    il2::Handle<::game::Bag> bag;
    il2::Handle<::game::SosigWearable> clothes;  // what enemies and merchants can have on
    il2::Handle<::game::StoreBox> box;           // out of a store, or with ammunition in it
    /// The game puts it back when it falls into a pit: the way out of a level hangs on it.
    bool irreplaceable = false;
    bool card = false;  // SecCard: doors and exits open to it
    /// While my player wears it he sees a copy, with pockets that show what is in the real ones.
    il2::Handle<::game::GameObject> copy;
    std::vector<il2::Handle<::game::Pocket>> shown;
    bool stores() const { return !pockets.empty() || !grids.empty(); }
};

class Anatomies {
public:
    Anatomy& of(const Body&);
    void clear();
    /// Once in a while: drops some of those whose item is gone.
    void sweep(Things&);

    /// This body has just been taken off another one.
    void watch(::game::VirtualRigidbody*);
    /// In every frame: gives a new half to those that have lost theirs.
    void revive();

private:
    struct Loose {
        il2::Handle<::game::VirtualRigidbody> body;
        int looks = 0;
    };

    std::unordered_map<Thing, Anatomy> all_;
    std::unordered_map<content::Index, u16> kinds_;
    std::vector<Thing> turn_;
    std::vector<Loose> loose_;
};

/// Joined and taken apart within one frame, a body of the game finds its old half again, which is on its way out and held
/// still. It takes that for what it is itself, and in the next frame it has none: the thing hangs in the air for ever and
/// cannot be gripped. So whoever takes something apart keeps this over it.
class Movable {
public:
    explicit Movable(Anatomies& anatomies) : anatomies_(anatomies) {}
    void note(::game::VirtualRigidbody*);
    ~Movable();
    Movable(const Movable&) = delete;

private:
    Anatomies& anatomies_;
    std::vector<std::pair<il2::Handle<::game::VirtualRigidbody>, bool>> was_;
};

/// Everything that is moved, switched off and freed together with an item. The game's objects in here are scripts, which
/// live as long as they stand in the scene; use it within one call, and make it anew after anything was joined, separated
/// or destroyed.
struct Assembly {
    /// One body of the game's physics.
    struct Piece {
        ::game::CompoundRigidbody* compound = nullptr;  // of several joined things, or of what a hand has gathered …
        ::game::VirtualRigidbody* single = nullptr;     // … or a thing for itself …
        Body* plain = nullptr;                          // … or one that has nothing but a Rigidbody
    };
    std::vector<Body*> items;                        // of all pieces, also those that are going away
    std::vector<::game::VirtualRigidbody*> parts;    // items and barrels
    std::vector<Piece> pieces;                       // first the one that the asked item is in; an open barrel is one of its own

    /// Null when it has none yet: it has never been switched on.
    static ::game::Rigidbody* body(const Piece&, Anatomies&);
    static ::game::Transform* top(const Piece&);
    static ::game::Throwable* throwable(const Piece&, Anatomies&);
    bool has(const ::game::VirtualRigidbody*) const;
};

/// Like Things::group(): of what a hand has gathered each is for itself, although one body carries them all.
/// False: it is gone. One that is going away still counts.
bool assemble(Things&, Thing, Assembly& out);

/// Several rounds or magazines in one hand, or a stack of them in a pocket: joined by the game, but each is an item for itself
/// as long as it is not stored. Null: it is none.
::game::MultiGrabInstance* handful(::game::CompoundRigidbody*);

}  // namespace coop::items
