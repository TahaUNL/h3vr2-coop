// Host: what a guest does to a merchant costs him nothing (docs/ENEMIES.md, 3b). A body of the game loses something in five functions only, and in a pit. Each of them is asked here
// whose deed it is and whose body. All else goes on: he flinches, falls and is stunned, and the marks are on him. What would have been his death knocks him out.
#pragma once

#include "il2/il2.hpp"

#include <memory>
#include <vector>

#include "il2/guard.hpp"

namespace game {
struct DamageSource;
struct MeleeBlade_Cut;
struct SosigBody;
struct SosigLink;
}  // namespace game

namespace coop::enemies {
class Host;
}

namespace coop::enemies::glue {

class GameAiWorld;
class Real;

class Mercy {
public:
    Mercy(Feature& feature, const std::unique_ptr<Host>& host, const GameAiWorld& air) : feature_(feature), host_(host), air_(air) {}

    void install();
    /// What the last frame has left open, because the game has thrown in between.
    void frame_starts() { blow_ = {}, cut_ = {}; }
    void let_go() { frame_starts(), hosts_.clear(); }

private:
    void install_blows();
    void install_blades();
    void install_pits();

    /// Null: he is nobody of the five, nobody knows him, or he is dead: a dead one bursts for everybody.
    Real* merchant(::game::SosigBody*) const;
    /// By this source somebody else than the host's player has done it.
    bool is_a_guests(const ::game::DamageSource&) const;
    /// The same by what combat knows of the moment, and by the source only when it knows nothing. Null: there is none.
    bool is_a_guests_deed(const ::game::DamageSource*) const;
    /// Nothing of it may cost him anything, and where he falls now a guest has thrown him. Null: it may.
    Real* spared(::game::SosigBody*, const ::game::DamageSource*) const;
    static void knock_out(::game::SosigBody*);
    bool is_a_guests(::game::MeleeBlade_Cut*);

    Feature& feature_;
    const std::unique_ptr<Host>& host_;
    const GameAiWorld& air_;

    /// How much a link can lose by blows within a second: a guest's take nothing of that away from the host's.
    struct Blow {
        ::game::SosigLink* link = nullptr;
        float refilled = 0, mustard = 0, integrity = 0;
    } blow_;
    /// The blade of a guest moves in him now, or comes out.
    struct Cut {
        bool guests = false, known = false;
        float internal = 0;  // the wound that opens when it comes out, as the host has left it
    } cut_;
    std::vector<il2::Handle<::game::MeleeBlade_Cut>> hosts_;  // blades in one of the five that were the host's last, or an enemy's: what they do while nobody has them is no guest's deed
};

}  // namespace coop::enemies::glue
