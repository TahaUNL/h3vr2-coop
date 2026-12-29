// Something invisible that my player can grip where there is only a picture. The game finds it, holds it and lets go of it
// like the pocket on his shoulder: a box that hands feel and nothing else, with a body and an Interactable without grab points.
#pragma once

#include <memory>
#include <optional>
#include <vector>

#include "base/math.hpp"
#include "game/content.hpp"
#include "game/items/glue/pockets.hpp"
#include "game/items/glue/sizes.hpp"
#include "game/local_player.hpp"
#include "il2/runtime.hpp"

namespace game {
struct BoxCollider;
struct GameObject;
struct Interactable;
struct InteractionHand;
struct Rigidbody;
struct Transform;
}  // namespace game

namespace coop::items {

class Grip {
public:
    /// `on`: hangs on this and goes with it, and only one hand at a time has it. Null: stands by itself, for as many hands as the game
    /// allows with the thing.
    Grip(content::Index item, ::game::Transform* on);
    /// The hands that are closed around it open. Also right when the scene has ended before.
    ~Grip();
    Grip(const Grip&) = delete;
    Grip& operator=(const Grip&) = delete;

    void place(const Pose&);
    /// It hangs on another player, in this slot; null: not any more. Then a hand is as near to it as to the middle of the pocket, like in the
    /// game. `moved`: see Port::set_handle.
    void hangs(const Place* pocket, Vec3 moved);
    /// Once in a frame: what is in the pocket, before the circles are shown …
    void fill(Circles&) const;
    /// … and afterwards: a hand finds it everywhere in the circle that is seen.
    void reach_around(const Circles&);
    bool is(const ::game::Interactable*) const;
    /// Of one that hangs on something.
    std::optional<local::Hand> held_by() const;
    /// Opens the hands that are closed around it.
    void let_go();
    void grip_at(::game::GameObject* piece);
    /// An enemy's weapon: it has the shapes of the real one, and the game measures to the points at which it lets a hand take hold of that. Else a
    /// guest finds it from further away than the host.
    void be_like_the_real_one(bool);
    /// It is a box as large as this around its root, and not as its prefab.
    void size_like(Vec3 box);
    /// The scene has ended: nothing of it is touched any more.
    void forget();

    /// One of all that there are, whoever has made it.
    static bool is_one(const ::game::Interactable*);

private:
    void size_up();
    bool hovered() const;
    void fit(const Circles* = nullptr);
    void measure_from(Vec3 point);
    /// The point of it that is in the middle of the pocket, in the space of the slot.
    Vec3 hook() const { return pocket_->pose.point(size_->hook * pocket_->scale); }

    content::Index item_;
    bool alone_;
    const Size* size_ = nullptr;
    std::optional<Size> own_;  // not that of the prefab
    Vec3 felt_{1e9f, 0, 0};  // from there the game measures how near a hand is
    std::optional<Place> pocket_;  // of the player on whom it hangs
    Vec3 moved_;
    u32 around_ = 0;  // the circle that its box holds
    il2::Handle<::game::GameObject> object_;
    il2::Handle<::game::Transform> transform_;
    il2::Handle<::game::Interactable> grip_;
    il2::Handle<::game::Rigidbody> body_;
    il2::Handle<::game::BoxCollider> box_;
    std::optional<content::Prefab> real_;  // kept for as long as its points are here: how the hand closes around them is an asset of its own
    bool like_it_ = false;
    std::vector<il2::Handle<::game::GameObject>> copied_;
};

}  // namespace coop::items
