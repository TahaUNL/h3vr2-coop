// The holsters of the friends, as circles: the transparent shapes that the game draws of the pockets of a belt or a vest for whoever wears
// it. They are all that is seen of his holsters, full or empty. Here his belt and his vest are worn by nobody, so the shapes are copied from what
// the game puts on a player who wears the same.
#pragma once

#include <array>
#include <functional>
#include <vector>

#include "base/math.hpp"
#include "game/content.hpp"
#include "game/items/fields.hpp"
#include "game/items/hanging.hpp"
#include "il2/runtime.hpp"

namespace game {
struct GameObject;
struct Pocket;
struct Transform;
}  // namespace game

namespace coop::items {

struct Seen;  // items.hpp

/// What the game draws of one pocket.
struct Circle {
    il2::Handle<::game::GameObject> shape;  // null: nothing
    il2::Handle<::game::Pocket> pocket;
    Pose at;        // of the shape, in the space of what is worn. Of the holster on the back: in the space of its slot
    Vec3 scale{1, 1, 1};
    Measures size;  // in the space of the shape, as large as it is drawn. The hook is in the middle of the pocket
};
/// Of a belt or a vest as a player wears it (content::Role::Worn, or WearableSlot.wearingPrefabInst), in the order in which Place::pocket counts
/// them.
std::vector<Circle> circles_of(::game::GameObject* worn);
/// The game has no shape for the holster on the back. For everybody it is the sphere of a pistol's holster, 15 cm, always of the same belt. Null
/// until that is loaded, which begins with the first call.
const Circle* circle_of_the_back();
/// Nobody needs that belt for now.
void give_the_lender_back();

/// Every circle that is drawn on a friend in this frame, as it stands there. After the items' late().
void each_circle_on(PeerId, const std::function<void(const Seen&)>&);

class Circles {
public:
    Circles();
    ~Circles();
    Circles(const Circles&) = delete;
    Circles& operator=(const Circles&) = delete;

    // ---- what is in the pockets, said anew before every show(). One of which nothing is said is empty.
    /// `hook`: where the thing has the point that belongs into the middle of the pocket, in the space of the slot. `moved`: how far to his clothes
    /// the core has moved it, in the space of the link of his body. `near`: a hand could take it; the circle grows.
    void full(const Place&, Vec3 hook, Vec3 moved, bool near);
    /// Something is locked to this pocket, and nothing is said of what is in it.
    void lock(PeerId who, u8 at, u8 pocket);

    /// Once in a frame, when the bodies stand where they are drawn.
    void show(float dt);

    /// Which circle is around a thing that hangs there: its number among all that were ever made. 0: none.
    u32 around(const Place&, Vec3 hook) const;
    /// The box of that circle, in the space of the thing.
    void box(const Place&, Vec3 hook, Vec3& low, Vec3& high) const;
    void each(PeerId, const std::function<void(const Seen&)>&) const;
    int count() const;

    /// Nobody shows them any more: the session has ended, or the feature is switched off.
    void clear();
    /// The scene has ended: nothing of it is touched any more.
    void forget();

private:
    struct One {
        Circle model;
        il2::Handle<::game::GameObject> object;  // null: not made yet
        il2::Handle<::game::Transform> stands;
        u32 number = 0;
        Pose at;     // the game's own place for it, in the space of the link
        Vec3 empty;  // from there to his clothes, as long as nothing is in it
        Gliding glide;
        Paint paint = Paint::Plain;
        u32 told = 0, locked = 0;  // the frame in which something was said of it, see above
        Vec3 moved;
        bool near = false, copies = false, holds_locked = false;
    };
    /// What he wears in one slot.
    struct Piece {
        content::Index item = content::kNone;
        content::Prefab prefab;  // mesh and paint go with it
        bool looked = false;     // its pockets are known
        float lift = 0;
        std::vector<One> pockets;
    };
    static constexpr int kPieces = 3;
    struct Friend {
        il2::Handle<::game::GameObject> root;
        il2::Handle<::game::Transform> stands;  // where the link of his body is on which all of it hangs
        std::array<Piece, kPieces> pieces;
        bool there = false, back = false, seen = false;  // `back`: he was to be seen in the last frame already
        int troubles = 0;
        float pause = 0;
    };

    static int piece_of(u8 slot);
    One* find(PeerId who, u8 at, u8 pocket);
    const One* holds(const Place&, Vec3 hook) const;
    void show(Friend&, PeerId who, float dt, int& left);
    void wear(Piece&, content::Index item);
    /// `slot_on_him`: in the space of the link. False: nothing is loaded yet.
    bool look(Piece&, u8 slot, const Pose& slot_on_him);
    void settle(Piece&, u8 slot);
    void make(One&, ::game::Transform* on);
    void draw(Piece&, One&, float dt);
    void take_away(Friend&);

    std::array<Friend, rep::kMaxPeers> friends_;
    u32 frame_ = 1, made_ = 0;
};

}  // namespace coop::items
