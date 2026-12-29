// How my player gets hurt: by what, how much, and where it hit him (map 07, 4.3). Every way to lose health at once goes
// through one function of the game, and three others say what kind of thing it was.
#pragma once

#include <functional>
#include <vector>

#include "base/mutation.hpp"
#include "game/bodies/life.hpp"
#include "il2/guard.hpp"

namespace game {
struct ProjectileEvent;
}

namespace coop::bodies::glue {

class Suffering {
public:
    /// `hurt` is called when he has lost something, from inside the game's code; with an amount of 0 when a bullet has met
    /// him who was dead already. `painted`: whether the game's own figures of him get their wounds from us just now.
    Suffering(Feature& feature, std::function<void(const Hurt&)> hurt, std::function<bool()> painted) : feature_(feature), hurt_(std::move(hurt)), painted_(std::move(painted)) {}
    void install();
    /// The game is about to hear of a hit at `told`. Really it was here, `at` in the world.
    void really(Vec3 told, const Spot& spot, Vec3 at) { places_.push_back({told, spot, at}); }
    /// At the start of a frame. A function of the game that has ended with an exception has left its mark here.
    void frame() {
        if (!COOP_MUT("a_blow_goes_on_for_ever")) causes_.clear();
        healths_.clear();
        places_.clear();
        for (Burst& b : bursts_) b.frames++;
        std::erase_if(bursts_, [](const Burst& b) { return b.frames > 1; });
    }

private:
    /// One of those functions, while it runs.
    struct Cause {
        Hurt hurt;  // what is known of it before he loses anything
        bool told = false;
    };
    /// A grenade that has gone off. Its fragments arrive in the same frame, which can have begun before it or after it.
    struct Burst {
        Vec3 at;
        float thrown = 0;  // joules, in all directions
        int frames = 0;    // since then
    };
    /// What my player was hit at, against what the game was told of it.
    struct Place {
        Vec3 told;
        Spot spot;
        Vec3 at;
    };
    const Place* place_of(Vec3 told) const;
    void bullets();
    void blows();
    void blasts();
    Piece piece_of(const ::game::ProjectileEvent&) const;

    Feature& feature_;
    std::function<void(const Hurt&)> hurt_;
    std::function<bool()> painted_;
    std::vector<Cause> causes_;   // the innermost last
    std::vector<float> healths_;  // and what he had before
    std::vector<Burst> bursts_;
    std::vector<Place> places_;   // of this frame
};

}  // namespace coop::bodies::glue
