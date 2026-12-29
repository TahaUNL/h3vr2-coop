// The hands of another player: a glove of the game each, as bones and skin and nothing else. No script of the game knows
// them, so nothing moves them but the stream of their owner (map 05, 7.5).
#pragma once

#include <array>
#include <memory>

#include "game/bodies/glue/workshop.hpp"
#include "game/content.hpp"
#include "game/local_player.hpp"
#include "il2/guard.hpp"
#include "il2/runtime.hpp"

namespace game {
struct GameObject;
struct Renderer;
struct Transform;
}  // namespace game

namespace coop::bodies::glue {

class Hands {
public:
    /// `parts`: a hand that makes trouble is booked there. A glove that cannot be made leaves the hand bare, a bare hand that
    /// cannot be made leaves him without: that is no reason to be without the rest.
    Hands(Workshop& workshop, Feature& parts) : workshop_(workshop), parts_(parts) {}
    Hands(const Hands&) = delete;
    Hands& operator=(const Hands&) = delete;

    /// What they wear, from the next step on. kNothing: a bare hand.
    void wear(local::ItemIndex left, local::ItemIndex right);
    /// Makes one hand. True: both are as they should be. False: there is more to do, or a glove is still loading.
    bool step();
    /// The game has destroyed one.
    bool gone() const;

    /// World. Fingers that nobody has told anything about keep the pose of the glove.
    void pose(const Pose (&wrists)[local::kHands], const local::Fingers (&)[local::kHands]);
    void show(bool);
    /// f(::game::Renderer*) for each skin.
    template <class F>
    void each_skin(F&& f) const {
        for (const One& hand : hands_)
            if (::game::Renderer* skin = hand.glove ? hand.glove->skin.live() : nullptr) f(skin);
    }

private:
    /// A hand of a glove, taken out of the pair.
    struct Glove {
        content::Prefab pair;  // before `root`: its meshes have to live longer than what shows them
        Own root;
        il2::Handle<::game::Transform> wrist;
        std::array<il2::Handle<::game::Transform>, local::kFingerJoints> joints;
        il2::Handle<::game::Renderer> skin;
        local::Fingers fingers{};  // as the joints have them …
        bool turned = false;       // … if they have been turned at all
    };
    struct One {
        local::ItemIndex wanted = local::kNothing;
        content::Prefab coming;         // the pair, while it is loading
        bool settled = false;           // what is there now is the best that there will be
        std::unique_ptr<Glove> glove;
    };
    std::unique_ptr<Glove> make(int hand, ::game::GameObject* original);
    void put(Glove&, int hand);

    Workshop& workshop_;
    Feature& parts_;
    std::array<One, local::kHands> hands_;
    // Where they are; a glove that is put on now is there at once.
    Pose wrists_[local::kHands];
    local::Fingers fingers_[local::kHands]{};
    bool visible_ = false;
};

}  // namespace coop::bodies::glue
