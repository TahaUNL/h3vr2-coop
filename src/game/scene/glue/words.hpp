// What my player is told: how long he has to lie there, and that somebody waits at an exit.
#pragma once

#include <string>

#include "game/run/run.hpp"
#include "game/scene/sign.hpp"
#include "il2/runtime.hpp"

namespace game {
struct GameObject;
struct RectTransform;
struct TMP_Text;
}  // namespace game

namespace coop::scene::glue {

/// Before his eyes, on the game's own sign for the dead.
class DeathScreen {
public:
    void new_scene() { *this = {}; }
    /// Once per frame. `watched`: beside whom he stands when he is out; kNoPeer: nobody yet.
    void show(const run::Death& death, rep::PeerId watched = rep::kNoPeer, double now = 0);

private:
    static constexpr double kReads = 8, kReadsAgain = 3;  // seconds that who is out reads it

    void write(const Sign& sign);

    il2::Handle<::game::GameObject> screen_;
    il2::Handle<::game::TMP_Text> text_;
    il2::Handle<::game::RectTransform> board_;
    Vec2 board_size_;  // as the game has made it
    Sign shown_;        // as it was looked at last
    bool there_ = false;
    double read_until_ = -1;  // below 0: he is not out
};

/// The half minute before a level ends, as messages.
class ExitCall {
public:
    /// Once per frame. `gate`: on this way what he carries is taken from him, and he has not been through it.
    void update(const run::Run& run, bool gate);

private:
    bool running_ = false;
    int next_ = 0;  // of the moments that are called out
};

}  // namespace coop::scene::glue
