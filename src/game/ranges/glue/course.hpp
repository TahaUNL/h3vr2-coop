// The courses of the practical range: PracticalShootingChallenge, of which the scene has fifteen, and their judge, ChallengeScene.
// At the host they are watched, and what the others have done is added; at a guest one is set up by the game's own function and
// neither judged nor ended. Functions throw when the game does.
#pragma once

#include <array>
#include <string>
#include <string_view>
#include <vector>

#include "game/ranges/course.hpp"
#include "game/ranges/glue/targets.hpp"
#include "il2/guard.hpp"
#include "il2/runtime.hpp"

namespace game {
struct ChallengeScene;
struct Challenge_Manager;
struct GameObject;
struct PauseMenu;
struct PracticalChallengeHandPanel;
struct PracticalShootingChallenge;
struct SavedPlayerState;
}  // namespace game

namespace coop::ranges::glue {

class CourseGame {
public:
    /// They are part of one scene only.
    void scene_ready();
    void forget();

    // ---- what the hooks have seen
    /// Setup of this one is about to begin. What it has laid out before and somebody else has by now stays with him.
    void sets_up(::game::PracticalShootingChallenge*, bool with_others);
    /// This scene is still being built: all fifteen are told to go before anybody has chosen one.
    bool being_built() const { return courses_.empty(); }
    /// It has ended.
    void was_set_up(::game::PracticalShootingChallenge*);
    /// DisableChallenge of this one is about to begin. True: it is the first one since a course was set up.
    bool goes(::game::PracticalShootingChallenge*);
    void has_gone(::game::PracticalShootingChallenge*);
    void kit_given();
    /// ResetPlayerKit of this one was asked for: whether it was set up since it has gone last.
    bool in_use(::game::PracticalShootingChallenge*);
    /// The mod itself wants the points worked out, for what hangs above the targets.
    bool judging() const { return judging_; }
    /// The points are about to be worked out by the time of the last shot. There may have been none in this attempt.
    void needs_a_time(::game::PracticalShootingChallenge*);

    // ---- both
    Standing standing();
    std::string id();
    std::vector<Found> survey() { return targets.survey(live()); }
    SceneTargets targets;
    bool start_room(std::string_view id, Pose& out);
    bool hand_on(int post);
    void shutter(int post, bool open);
    /// Is this in the hall of the course whose kit is just asked back?
    bool in_the_hall(Vec3) const;

    // ---- host
    void forget_last_shot();
    void lay_out(int nth);
    void count_shots(const ShotCount&, float last_shot);
    void put_clock(float elapsed);
    void end();

    // ---- guest
    void save_me();
    void give_me_back();
    void forget_me();
    int set_up(std::string_view id, int mode);
    void put_down();
    void call_off_own();
    void open_barrier();
    void let_run(bool on);
    ShotCount shots();
    void judge();
    void pause_menu(bool on, Feature&);

private:
    struct Course {
        il2::Handle<::game::PracticalShootingChallenge> it;
        std::string id;
        bool in_use = false;
    };
    ::game::PracticalShootingChallenge* live();
    Course* of(::game::PracticalShootingChallenge*);
    Course* of(std::string_view id);
    void look_at(::game::PracticalShootingChallenge*);
    void leave_what_others_have(::game::PracticalShootingChallenge*);
    ::game::GameObject* still_there(::game::PracticalShootingChallenge*, size_t n);
    void measure(::game::PracticalShootingChallenge*);
    void drop_own_guns();

    std::vector<Course> courses_;
    il2::Handle<::game::Challenge_Manager> manager_;
    il2::Handle<::game::ChallengeScene> judge_;

    // the one that was set up last
    il2::Handle<::game::PracticalShootingChallenge> it_;
    il2::Handle<::game::GameObject> walls_, barrier_;
    std::vector<il2::Handle<::game::PracticalChallengeHandPanel>> posts_;
    u64 made_ = 0;
    bool first_goes_ = false;
    bool no_time_ = false;    // that of the attempt before was taken away
    bool judging_ = false;
    Pose hall_;               // of the course whose kit is asked back
    bool hall_known_ = false;
    std::vector<Lying> laid_;   // SpawnedItems of this attempt on their tables, first those of the game in the order of its list
    bool measured_ = false;     // it is known how much room those take

    il2::Handle<::game::SavedPlayerState> saved_;
    bool own_guns_lent_ = false;  // `saved_` stands where the game looks for them
};

}  // namespace coop::ranges::glue
