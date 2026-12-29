// "The mod is doing this": while an Applying lives, the game changes because of the registry and not
// because of the local player. Observers ignore what happens, hooks let it through, statistics and
// quests do not count it.
#pragma once

namespace coop::game {

class Applying {
public:
    enum class Credit : bool {
        Nobody,      // somebody else's deed
        LocalPlayer  // shown late, but it was my player who did it: statistics count it
    };

    explicit Applying(Credit credit = Credit::Nobody) : before_(state_) { state_ = {true, credit == Credit::LocalPlayer}; }
    ~Applying() { state_ = before_; }
    Applying(const Applying&) = delete;
    Applying& operator=(const Applying&) = delete;

    static bool active() { return state_.active; }
    /// Active, and nobody here gets the credit.
    static bool foreign() { return state_.active && !state_.credited; }

private:
    struct State {
        bool active, credited;
    };
    inline static State state_{};
    State before_;
};

}  // namespace coop::game
