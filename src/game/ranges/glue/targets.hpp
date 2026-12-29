// The targets of a scene or of a course as the game has them, and as a Look: SimpleRespawningBullseye, PaperTarget with its
// PaperTargetDisplay, ComplexTarget; in a course also PopTarget and BreakableProp. Functions throw when the game does.
#pragma once

#include <vector>

#include "game/ranges/targets.hpp"

namespace game {
struct PracticalShootingChallenge;
}

namespace coop::ranges::glue {

class SceneTargets {
public:
    SceneTargets();
    ~SceneTargets();

    /// All that are shared, in the order in which their numbers count. Once per scene, when it stands. Of each: how the
    /// scene has made it, also when it was hit since.
    std::vector<Found> survey();
    /// Those of a course that was set up, in its own order: sheets, steel, plates.
    std::vector<Found> survey(::game::PracticalShootingChallenge*);
    /// The scene goes.
    void forget();

    /// False: it is not there (any more).
    bool read(int target, Look& out);
    void show(int target, const Look&, bool hit);

private:
    struct Spot;
    std::vector<Spot> spots_;
};

}  // namespace coop::ranges::glue
