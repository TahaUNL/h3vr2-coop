// The mustard that runs out of a puppet: the effect and the sound of the game, driven by the game's law (bleeding.hpp).
#pragma once

#include "il2/runtime.hpp"

#include "game/puppet/bleeding.hpp"

namespace game {
struct IPlayingSound;
struct SosigBody;
struct Transform;
}  // namespace game

namespace coop::puppet::glue {

class Blood {
public:
    ~Blood() { silence(); }

    /// From this place in the space of the link, that much per second at first. 0: it stops.
    void flow(::game::SosigBody* body, ::game::Transform* link, Vec3 at, Vec3 direction, float rate, bool heard);
    /// Once per frame.
    void tick(::game::SosigBody* body, float dt);
    void stop(::game::SosigBody* body);
    /// What runs out now, per second.
    float rate() const { return flows_ ? law_.rate() : 0; }

private:
    void silence();
    void show(::game::SosigBody* body);

    Bleeding law_;
    bool flows_ = false, heard_ = true;
    float shown_ = 0;  // how strong it is as drawn
    il2::Handle<::game::IPlayingSound> sound_;
};

}  // namespace coop::puppet::glue
