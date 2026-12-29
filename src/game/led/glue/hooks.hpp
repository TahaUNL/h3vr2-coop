// What the host's game has to be told about a weapon that a guest's hand leads: that somebody has it in his hand, who that is, and how strong he is.
#pragma once

#include <optional>

#include "game/applying.hpp"
#include "game/led/glue/guest.hpp"
#include "game/led/glue/host.hpp"
#include "il2/guard.hpp"

namespace coop::led::glue {

class Hooks {
public:
    Hooks(Feature& feature, Host& host, Guest& guest) : feature_(feature), host_(host), guest_(guest) {}
    void install();
    /// Before a step and before a frame: a function of the game that has thrown has not said that it is over.
    void clean() { foreign_.reset(), plain_ = false, fist_ = nullptr; }

private:
    /// While the game deals with a contact of something that is led: he who has the hand hears it strike and tells the others how that sounds, and it is his deed.
    void deals_with(Host::One*);
    void install_fists();
    void install_what_feels_it();

    Feature& feature_;
    Host& host_;
    Guest& guest_;
    std::optional<coop::game::Applying> foreign_;
    bool plain_ = false;  // the game is to reckon as if nobody had it in his hand; the rest is done here
    Fists::One* fist_ = nullptr;
    bool thrown_back_ = false;  // Muscle Meat has added its push to this contact
};

}  // namespace coop::led::glue
