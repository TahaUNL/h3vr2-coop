// What the numbers of the law need of the game: the shapes of a thing, how strong my player is, and the enemies as they stand.
#pragma once

#include <array>
#include <vector>

#include "game/items/items.hpp"
#include "game/led/law.hpp"
#include "game/led/wish.hpp"
#include "il2/runtime.hpp"
#include "rep/types.hpp"

namespace game {
struct HandCollider;
struct Rigidbody;
struct Sosig;
struct SosigLink;
struct Throwable;
struct Transform;
}  // namespace game

namespace coop::led::glue {

/// An item as the physics moves it, over several frames.
struct Held {
    il2::Handle<::game::Throwable> throwable;
    il2::Handle<::game::Rigidbody> body;
    il2::Handle<::game::Transform> top, item;
    std::vector<Box> boxes;  // its solid parts, in the space of the item
    float reach = 0;         // metres from the item to the furthest of them

    /// False: it does not stand here.
    bool look(rep::EntityId);
    bool there() const;
    /// Of the item.
    Pose pose() const;
    /// How it moves: of the body, m/s and rad/s.
    Moves moves() const;
};

/// The game's own hand, the part of it that is solid: that of my player, or a copy of it that a guest's hand leads.
struct Palm {
    il2::Handle<::game::HandCollider> hand;
    il2::Handle<::game::Rigidbody> body;
    il2::Handle<::game::Transform> top;
    std::vector<Box> boxes;  // in the space of the hand
    float reach = 0;

    /// False: there is none.
    bool look(::game::HandCollider*);
    bool there() const;
};

/// My player presses the grip on the side of this hand: for the game that is a fist, and it counts three times.
bool is_closed(::game::HandCollider*);
/// How the game pulls at this one while it is in a hand (Throwable.OnFixedUpdate).
Hold hold_of(::game::Throwable*);
/// Somebody whom only one of the two machines has stands beside this thing or this hand, of such a length: at a guest's one of his own people whom the host does not have, at the host's a merchant whom
/// this guest has not found and does not see. The one would stop his hand on his machine and not here, and the copy would go on into whoever stands behind; the other it would strike, and he strikes at
/// nobody there. So nothing is led beside such a one, and what he does to others counts as he tells it, as without a copy. (What sticks in somebody whom both have goes on.)
bool beside_his_own(Vec3 at, float reach);
bool beside_one_he_does_not_see(rep::PeerId guest, Vec3 at, float reach);

/// How much harder my own player strikes than others.
Powers my_powers();
/// How heavy the game makes what is in a hand of somebody with this Muscle Meat.
inline float weight_by(const Powers& p) { return p.meat > 0 ? p.meat : 1; }

/// A real enemy, and where he has stood during the last second.
class Enemy {
public:
    explicit Enemy(rep::EntityId id) : id(id) {}
    const rep::EntityId id;
    /// Before a step of the physics. `shown`: the host_time() under which the others have been shown him last. False: he is gone.
    bool step(double shown);
    const Record& record() const { return record_; }
    const std::array<Moves, kLinks>& moves() const { return moves_; }
    bool wanted = false;

private:
    bool look();
    il2::Handle<::game::Sosig> sosig_;
    il2::Handle<::game::Transform> root_;
    std::array<il2::Handle<::game::SosigLink>, kLinks> links_;
    std::array<il2::Handle<::game::Transform>, kLinks> at_;
    std::array<Moves, kLinks> moves_{};
    Record record_;
};

}  // namespace coop::led::glue
