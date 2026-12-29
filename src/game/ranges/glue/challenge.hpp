// The game's timed challenge: Challenge_Manager with its runner, Challenge. On the host it is watched and struck; on a
// guest the same targets are put up by a runner that never runs. Functions throw when the game does.
#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "game/ranges/rules.hpp"
#include "game/ranges/timed.hpp"
#include "il2/runtime.hpp"

namespace game {
struct Challenge;
struct Challenge_Manager;
struct ConfigurableRespawningBullseye;
}  // namespace game

namespace coop::ranges::glue {

class ChallengeGame {
public:
    /// Challenges are part of two scenes; elsewhere there is nothing to find.
    void scene_ready();
    void forget();

    // ---- what is
    Running running();
    /// Id of the challenge that runs.
    std::string id();
    Chosen chosen(::game::Challenge_Manager*);
    /// The manager is about to show this total, and this time: of a course, that of the last shot.
    Result completed(::game::Challenge_Manager*, float time, float total);
    /// What it is about is a course of the practical range, not a timed challenge.
    static bool of_a_course(::game::Challenge_Manager*);
    /// Which target of the runner this is. -1: none.
    int number_of(::game::ConfigurableRespawningBullseye*);

    // ---- host
    void strike(int target, Vec3 at);

    // ---- guest
    int set_up(std::string_view id);
    /// From inside set_up(): the game puts out what belongs to the challenge.
    bool giving_out() const { return giving_out_; }
    void mark(int target, bool down, bool hit);
    /// True: a challenge of my own was called off, and the game takes my player away for it: black, jump, sight.
    bool take_down();
    Pose bay();
    void show_clock(float elapsed);

    static std::string title(std::string_view id);
    void put_card_away();

private:
    ::game::ConfigurableRespawningBullseye* target(int);

    il2::Handle<::game::Challenge_Manager> manager_;
    il2::Handle<::game::Challenge> runner_;
    // Its first target, to notice when they are new. The handle keeps it, so no other object can have its address.
    il2::Handle<::game::ConfigurableRespawningBullseye> first_;
    u64 made_ = 0;

    bool standing_ = false;     // what set_up() has made
    bool giving_out_ = false;
    std::vector<Vec3> scales_;  // of its targets; going down the game forgets them
};

}  // namespace coop::ranges::glue
