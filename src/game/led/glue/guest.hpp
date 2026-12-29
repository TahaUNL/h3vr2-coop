// The guest's half with the game: what his hands have or have just thrown, whether an enemy is near, and what his hand wants of it. Told with every network tick while it matters.
#pragma once

#include <optional>
#include <string>
#include <vector>

#include <array>

#include "game/led/glue/things.hpp"
#include "game/led/tell.hpp"

namespace game {
struct Throwable;
}

namespace coop::led::glue {

class Guest {
public:
    /// Before the game reckons how what is in his hands is to move (UpdateManager.RunFixedUpdates), and after it: second hand, aiming and recoil are in it.
    void steps();
    void stepped();
    /// The game is about to put him somewhere else at once with this in his hand.
    void leaps(::game::Throwable*, const Pose& from, const Pose& to);
    /// His hand has just opened, and the game has given it its speed.
    void opens(::game::Throwable*);
    /// The end of a frame, after the items.
    void late(double now);
    /// The host says that its blade is in nobody there.
    void is_out(rep::EntityId);
    void forget() { mine_.clear(), bare_ = {}; }
    /// How many of them are being told of.
    int near() const;
    /// Where the hand of my player wants this item, in the last step. Nothing: it is in no hand.
    std::optional<Pose> wants(rep::EntityId) const;

private:
    struct Mine {
        rep::EntityId id = rep::kNoEntity;
        Held held;
        bool weapon = false;             // the game lets one strike with it
        bool in_hand = false;
        std::optional<Pose> wanted;      // of the item, in the last step
        bool loose = false;              // Wish::loose
        Moves before;                    // as it moved when the last step began
        const void* hand = nullptr;      // the one that has gripped it first
        std::optional<Quat> turned;      // as it is wanted in the space of that hand
        Teller teller;
        bool beat = false;
    };
    Mine* with(rep::EntityId);
    void look_at_hands();
    /// False: it is over.
    bool tell(Mine&, double now);
    struct Bare {
        Palm palm;
        Teller teller;
        bool beat = false;
        std::optional<Pose> was, room;  // where his hand and his room were with the last network tick
        double then = 0;
    };
    void tell_hand(items::Hand, double now);

    std::array<Bare, 2> bare_;
    std::vector<Mine> mine_;
    std::vector<u8> bytes_;
};

}  // namespace coop::led::glue
