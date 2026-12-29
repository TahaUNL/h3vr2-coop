// In the game nobody bumps into a body that lies there: its player walks over it. The pictures of the others are solid and are led by hand, so
// whoever walks would push it about. Whatever is limp lets them pass, on every machine: one who is dead or knocked down, what has come off him, what
// hangs on him, and the corpses of players. Everything else goes on meeting it: bullets, blades and clubs, hands, the ground.
#pragma once

#include "il2/runtime.hpp"

#include <vector>

#include "il2/guard.hpp"

namespace game {
struct Collider;
struct Component;
struct SosigBody;
}  // namespace game

namespace coop::puppet::glue {

extern Feature g_limp;

/// The game's own people on this machine: the host's enemies, and everybody whom one can talk to.
class Limp {
public:
    /// SosigBody.SetBodyState has run. The game does not say like this that somebody gets up: that is seen by look().
    void falls(::game::SosigBody*);
    /// Those who lie there already when a session begins.
    void find();
    /// Once per frame. Whoever stands by himself again is as solid as all who stand, but not while a hand has him, and not while one of the
    /// pictures stands in him: the physics would throw him aside. When this has stopped, everybody.
    void look();
    /// Everything is as the game has made it, also when this has stopped.
    void give_back();
    size_t size() const { return all_.size(); }

private:
    using Parts = std::vector<il2::Handle<::game::Collider>>;
    /// The gun that he still has in his hand, or a knife that sticks in him: when it is pushed it draws him along. Once it does not hang on him any more
    /// it is a thing like any other.
    struct Hung {
        il2::Handle<::game::Component> thing;
        Parts parts;
        bool still = true;
    };
    struct One {
        il2::Handle<::game::SosigBody> body;
        /// All that is solid of him. A hat that falls off is one of these for as long as he lies there.
        Parts parts;
        std::vector<Hung> hung;
    };
    static void look_at_what_hangs_on(One&, ::game::SosigBody*);
    static void meets_again(const Parts&);
    static void meets_again(const One&);

    std::vector<One> all_;
};

}  // namespace coop::puppet::glue
