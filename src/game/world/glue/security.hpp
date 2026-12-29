// The alarm, and the gate in front of the exits.
#pragma once

#include <set>

#include "game/world/glue/things.hpp"

namespace game {
struct ItemDestroyerGate;
}

namespace coop::world::glue {

/// The security system of a level. Its Alert and CancelAlert may run on a guest too: lights, sounds, music and turrets
/// follow it on every machine. Only the enemies that it calls must not come there.
class Siren {
public:
    explicit Siren(Parts& parts) : parts_(parts) {}

    AlarmPort::Alarm alarm();
    void alert(bool has_position, Vec3 position);
    void show(bool has_position, Vec3 position);
    void set_left(float seconds);
    void end();
    bool note();

    /// This machine is a guest in this level: enemies come from the host. Asked in every frame.
    void guest(bool is);
    void forget() { borrowed_ = false; }

private:
    Parts& parts_;
    bool borrowed_ = false, sends_enemies_ = false;
};

/// ItemDestroyerGate: the game runs it for its own player alone.
class Gates {
public:
    Gates(Parts& parts, Things& things) : parts_(parts), things_(things) {}

    /// The level was looked at.
    void scene_stands();
    void clear() {
        gates_.clear();
        shown_.clear();
    }
    /// Things of others that lie in it while my player is cleaned become mine, so that they end for everybody.
    void update();

    AirlockPort::Doors doors(int number);
    bool inside(int number);
    bool cleaning(int number);
    void clean(int number);
    void show_cleaning(int number);
    void wait(int number, float seconds);

    /// -1: not one of this level.
    int number_of(::game::ItemDestroyerGate* gate);
    /// Before its Update. False: the game's own does not run in this frame.
    bool may_update(::game::ItemDestroyerGate* gate);

private:
    ::game::ItemDestroyerGate* gate(int number);
    void begin(::game::ItemDestroyerGate* gate, bool only_shown);

    Parts& parts_;
    Things& things_;
    std::vector<int> gates_;
    std::set<int> shown_;  // somebody else is in it
};

}  // namespace coop::world::glue
