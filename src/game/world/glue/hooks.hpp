// Where the game asks before it does something, and where it tells that it has. Without a session every callback lets the
// game do what it always does.
#pragma once

#include "game/world/glue/security.hpp"
#include "game/world/glue/stash.hpp"
#include "game/world/glue/vending.hpp"

#include <map>
#include <memory>
#include <string_view>

#include "game/world/core.hpp"
#include "game/world/feed.hpp"

namespace game {
struct GameObject;
struct PhysicsButton;
struct RecyclR;
}  // namespace game

namespace coop::world::glue {

/// The recycler: whatever lies in its chute has to be mine before the button may destroy it.
class Recycling final : Recycler::Port {
public:
    explicit Recycling(Parts& parts) : parts_(parts), alive_(std::make_shared<bool>(true)) {}

    /// Its button. True: the game's own may run at once.
    bool pressed(::game::RecyclR* machine, double now);
    void update(double now) { recycler_.update(now); }
    void forget();

private:
    void foreign(std::vector<Recycler::Item>& out) override;
    void claim(const std::vector<Recycler::Item>& items, u32 ticket) override;
    void run() override;
    void refuse() override {}

    Parts& parts_;
    Recycler recycler_{*this};
    il2::Handle<::game::RecyclR> machine_;
    std::vector<il2::Handle<::game::GameObject>> things_;
    bool inside_ = false, at_once_ = false;  // pressed() is running; run() has come from inside of it
    std::shared_ptr<bool> alive_;            // the answer of the items feature can come after our end
};

class Hooks {
public:
    Hooks(World& core, Parts& parts, Gates& gates, VendingMachines& vending) : core_(core), parts_(parts), gates_(gates), vending_(vending), recycling_(parts) {}

    /// Once.
    void install();
    void update(double now) { recycling_.update(now_ = now); }
    void forget();
    /// Others can be here from now on. What my player has used up when he was alone the game has only hidden.
    void take_away_what_is_used_up();
    /// Another player has scanned this.
    void scanned(std::string_view ref_id);

private:
    void install_alarm();
    void install_gate();
    void install_slots();
    void install_buttons();
    void install_machines();
    void install_vending();
    void install_shutters();
    bool may_be_pressed(::game::PhysicsButton* button);
    /// For the log, once in five seconds: this would have done something here, and another machine decides about it.
    void held_back(const char* what);
    /// Lid and tray of a vending machine are told to go somewhere else.
    void say_why(int machine, const Vending::Doors& where);

    World& core_;
    Parts& parts_;
    Gates& gates_;
    VendingMachines& vending_;
    Recycling recycling_;
    Shutters shutters_;
    double now_ = 0;
    std::map<const void*, int> held_down_;  // buttons on which something of somebody else lies → asked again in this frame
    std::map<const void*, double> told_;    // held_back(): the text → when
};

}  // namespace coop::world::glue
