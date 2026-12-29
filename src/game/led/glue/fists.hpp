// The bare hands of guests in the host's game. For each of them a copy of the game's own hand stands here while an enemy is near it, unseen: a body of the physics that goes
// where the guest wants his hand, by the law by which the game moves the hands of its own player (HandCollider.ExecuteFixedUpdate). So a fist strikes, an open hand shoves and
// keeps somebody off, and Muscle Meat throws him, all by the game itself. A hand that holds something touches nothing, here as there; what it holds is led by itself (host.hpp).
#pragma once

#include <memory>
#include <optional>
#include <vector>

#include "game/items/items.hpp"
#include "game/led/glue/things.hpp"
#include "game/led/lead.hpp"

namespace game {
struct Collision;
struct HandCollider;
struct Rigidbody;
}  // namespace game

namespace coop::rep {
struct Entity;
}

namespace coop::led::glue {

class Fists {
public:
    struct One {
        rep::PeerId who = rep::kNoPeer;
        items::Hand hand = items::kLeft;
        Lead lead;
        Palm palm;            // the copy
        float mass = 0;       // as the game has made it, without Muscle Meat
        bool placed = false;  // it is where it is wanted
    };

    // ---- registry
    void streamed(const rep::Entity& player, items::Hand, double now);
    /// He is not in this world any more.
    void ended(rep::PeerId);

    // ---- frame
    /// This machine has stood still until this moment of the host's clock (Host::has_stood_still): no hand is led until the playback of its owner is past that.
    void stood_still(double until, double now);
    void update(double now);
    int leading() const { return leading_; }
    const std::vector<std::unique_ptr<One>>& all() const { return all_; }
    /// One step of the physics: from `is` to where it is wanted, or at once when nothing is near that it could touch.
    void goes(One&, const Pose& wanted, float dt);
    /// All of them go: the feature stops, the scene ends, or the world begins anew.
    void forget();

    // ---- from the hooks
    One* find(rep::PeerId, items::Hand);
    /// Null: it is my own player's hand.
    One* led_by(const ::game::HandCollider*);
    /// How hard he strikes with it, beside a hand of nobody in particular.
    static float arm(const Powers&, bool grip, ::game::HandCollider*);

private:
    bool make(One&);
    void begin(One&, double now);
    void end(One&, double now);

    std::vector<std::unique_ptr<One>> all_;
    int leading_ = 0;
    double stood_ = 0;
};

}  // namespace coop::led::glue
