// The vending machine with several players. Which app is open on its screen is common: a value like that of a door
// (props.hpp), and whoever opens one has opened it for all. What one does inside of an app is each player's own, and so is
// his way back.
//
// The lid of the recycler and the tray. The game moves them for who uses the screen, and asks sensors of its own whether
// something is still in them. Here every machine moves them by what all of them know: which app is open while somebody stands
// there, and who still needs them for something. Each says for himself what he needs, so both move everywhere at once.
#pragma once

#include <array>
#include <string>
#include <vector>

#include "game/world/port.hpp"
#include "game/world/props.hpp"

namespace coop::world {

/// How the screen here gets to an app that somebody else has opened.
enum class Turn : u8 {
    Stay,     // it is open
    Open,     // my page is left, and goes on my way back
    Return,   // to my page, which is one of this app: it is the last on my way back, because somebody else has opened something since
    Instead,  // of what somebody else has opened. That does not go on my way back: my page stays the last there
};
/// `mine`: my player has gone himself to where the screen is now. `last`: the app of the last page on his way back; -1: none.
Turn turn_to(int wanted, int open, bool mine, int last);

class Vending {
public:
    Vending(VendingPort& port, Props& props) : port_(port), props_(props) {}

    /// The level stands, and `props` knows its things.
    void set_level();
    void clear() { machines_.clear(); }
    void begin(rep::PeerId self);

    /// For Props::own_part.
    u64 my_part(int machine) const;

    /// What my player needs. Before the game's scripts of a frame and after them.
    void look(double now);
    /// My player has bought something: it is being loaded.
    void bought(int machine);
    /// It has appeared above the tray and falls.
    void came(int machine);

    struct Doors {
        bool lid = false, tray = false;  // it is to be open, it is to be out
    };
    /// False: nobody shares this machine, and the game does what it always does.
    bool shared(int machine) const;
    bool doors(int machine, Doors& out) const;
    /// For the log: by what doors() goes here. Who stands there and who needs what, by their numbers.
    std::string why(int machine) const;

private:
    struct Need {
        bool is = false;
        double last = 0;
        void look(bool now_needed, double now);
    };
    struct Machine {
        int thing = -1;
        VendingPort::Apps apps;
        Need lid, tray;
        // His screen is on, or as long as the game alone keeps them for him. Another one can come in just that time, and his word has a way to go: until then nothing is to move.
        Need here;
        double goes_until = 0;  // by the clock of the game
        u64 told = 0;           // his part when it was last looked at
        bool seen_in_the_lid = false, seen_on_the_tray = false;  // by the sensors here, also when it counts for nothing
        // on its way to the tray, by the clock of the game
        int loading = 0;
        double loads_until = 0, falls_until = 0;
    };
    static u64 part(const Machine&);
    Machine* find(int thing);
    const Machine* find(int thing) const { return const_cast<Vending*>(this)->find(thing); }

    VendingPort& port_;
    Props& props_;
    rep::PeerId self_ = rep::kHost;
    std::vector<Machine> machines_;
};

}  // namespace coop::world
