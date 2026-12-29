// Where the game asks the core what it may do, and tells it what happens. Without a session every callback lets the game do
// what it always does, except the two handlers of the challenge scenes.
#pragma once

#include <optional>
#include <string_view>

#include "game/items/items.hpp"
#include "game/ranges/core.hpp"
#include "game/ranges/glue/game_port.hpp"
#include "game/ranges/glue/parts.hpp"

namespace coop::ranges::glue {

class Hooks {
public:
    /// They belong to the whole feature: when the player switches it off, all of them let the game through.
    Hooks(Feature& whole, Core& core, GamePort& port, Parts& parts) : whole_(whole), core_(core), port_(port), parts_(parts) {}
    /// Once.
    void install();
    /// At the start of a frame: ends what a hook has begun and the game has not come back from.
    void frame();
    /// The dispensers may have filled themselves up while the hooks let everything through.
    void look_at_dispensers();

private:
    /// "Made by the scene" for the length of a function of the game. The hook behind it does not run when the game throws.
    class Making {
    public:
        void begin(items::Origin origin) {
            if (depth_++ == 0) scope_.emplace(origin);
        }
        void end() {
            if (depth_ > 0 && --depth_ == 0) scope_.reset();
        }
        void close() {
            depth_ = 0;
            scope_.reset();
        }

    private:
        std::optional<items::MadeBy> scope_;
        int depth_ = 0;
    };

    // A callback takes what il2::Hook gives it. It works while the whole feature does, and runs in the guard of its part.
    template <class M, class F>
    void before(Part& part, F f);
    template <class M, class F>
    void after(Part& part, F f);

    void install_deaths();
    void install_kit();
    void install_scenery();
    void install_starts();
    void install_lessons();
    void install_challenge();
    void install_course();

    Feature& whole_;
    Core& core_;
    GamePort& port_;
    Parts& parts_;
    Making making_;
    bool setting_up_ = false;   // a course
    bool comes_along_ = false;  // to one that was chosen in the other range
    bool up_there_ = false;     // "Return To Menu" is about to put him into the lobby
};

}  // namespace coop::ranges::glue
