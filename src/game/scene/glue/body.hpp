// My own player, as far as leaving, arriving and dying do something to him. Grinders, waiting in the dark and the mod
// itself take a lot from him: sight, movement, the use of his hands, the pause menu, solid things in his hands. All of
// it is given back here, whatever way out it takes.
#pragma once

#include <array>
#include <optional>
#include <vector>

#include "base/math.hpp"
#include "il2/runtime.hpp"

namespace game {
struct Collider;
struct Player;
enum class Player_DeathHandling : coop::i32;
struct Rigidbody;
}  // namespace game

namespace coop::scene::glue {

class Body {
public:
    /// Another scene has another player, and nothing has been taken from him.
    void new_scene() { *this = {}; }

    /// In every frame in which he must not see or move: he stands in the dark.
    void hold();
    /// In every frame in which he is dead and waits: he lies there and sees a little.
    void lie();
    /// In every frame in which he is out and walks about. `sees`: nobody keeps him in the dark.
    void haunt(double now, bool sees);
    /// It goes dark, he stands there, and he sees again. Only while he walks about like that.
    void carry(const Pose& feet, double now);
    bool carrying() const { return carried_.has_value(); }
    /// A dead hand has got something all the same.
    bool holds() const;
    /// The game takes him for dead, without a cry and without a word to the statistics.
    void lay_down();
    /// The game's own grinder has him: its GrindPlayer has just run.
    void ground();
    /// The view goes black, instead of a grinder.
    void fade_out(double now);
    bool fading(double now) const { return now < fade_until_; }

    /// Gives everything back.
    void release();
    /// The same, where a tube or a reset follows at once, which take care of his eyes.
    void release_blind();
    bool taken() const { return held_ || ground_; }

    void revive();
    void open_hands();
    /// In every frame in which a tube has him: his hands come along.
    void fetch_hands();
    /// Player._deathHandling: Custom, or what this scene says.
    void keep_dead(bool on);
    void set_way_back(const Pose& feet);
    /// A tube has written its exit there with a direction that means nothing (it takes a vector for angles).
    void straighten_way_back(float yaw);

    /// An open pause is over: it would live on in the next scene, with dead buttons and, for a player alone, without time.
    static void lift_pause();

private:
    void be_air(::game::Player*);
    void hands_touch_nothing(::game::Player*);
    void give_back_hands();
    void give_back_legs(::game::Player*);
    void go_on_carrying(double now);

    bool held_ = false, ground_ = false, lies_ = false, dimmed_ = false, haunts_ = false;
    bool thin_ = false;  // his capsule stops nothing
    struct Carried {
        Pose feet;
        double since = 0;
        int frames = -1;  // since he stands there; below 0: he does not yet
    };
    std::optional<Carried> carried_;
    double fade_until_ = 0;
    float dead_since_ = 0;
    std::array<il2::Handle<::game::Rigidbody>, 2> ghostly_;  // what the hands hold flies through everything
    struct OfHand {
        il2::Handle<::game::Collider> part;
        i32 passed;  // the layers that went through it before
    };
    std::vector<OfHand> airy_;  // his hands while he is dead
    std::optional<::game::Player_DeathHandling> stock_death_;
};

}  // namespace coop::scene::glue
