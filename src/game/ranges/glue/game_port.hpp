// What the core asks the game for. Every answer comes out of the guard of its part, so that nothing throws here: a target
// that cannot be read is not there, a challenge that cannot be put up is one that this game does not have.
#pragma once

#include "game/ranges/glue/belongings.hpp"
#include "game/ranges/glue/challenge.hpp"
#include "game/ranges/glue/course.hpp"
#include "game/ranges/glue/parts.hpp"
#include "game/ranges/glue/targets.hpp"
#include "game/ranges/port.hpp"

namespace coop::ranges::glue {

class GamePort final : public Port {
public:
    explicit GamePort(Parts& parts) : on_course_(*this), parts_(parts) {}

    SceneTargets targets;
    ChallengeGame challenges;
    CourseGame courses;
    Belongings belongings;
    Lessons lessons;

    void scene_ready();
    void forget();

    bool of_this_world() override;

    // ---- targets
    bool read(int target, Look& out) override;
    void show(int target, const Look&, bool hit) override;

    // ---- the timed challenge
    Running running() override;
    std::string challenge() override;
    void strike(int target, Vec3 at) override;
    int set_up(std::string_view challenge) override;
    void mark(int target, bool down, bool hit) override;
    void take_down() override;
    bool bay(Pose& out) override;
    void show_clock(float elapsed) override;
    std::string title(std::string_view challenge) override;
    void say(const std::string& title, const std::string& text) override;
    void put_card_away() override;

    // ---- the courses
    Standing standing() override;
    std::string course() override;
    std::vector<Found> course_targets() override;
    TargetPort& on_course() override { return on_course_; }
    bool start_room(std::string_view course, Pose& out) override;
    bool hand_on(int post) override;
    void shutter(int post, bool open) override;
    void forget_last_shot() override;
    void lay_out(int nth) override;
    void count_shots(const ShotCount&, float last_shot) override;
    void put_clock(float elapsed) override;
    void end_course() override;
    bool hands_are_mine() override;
    void open_hands_of_others() override;
    bool save_me() override;
    void give_me_back() override;
    void forget_me() override;
    int set_up_course(std::string_view course, u8 mode) override;
    void put_down_course() override;
    void call_off_own_course() override;
    void open_barrier() override;
    void let_run(bool on) override;
    ShotCount shots() override;
    void judge() override;
    Pose way_back() override;
    void pause_menu(bool on) override;

    // ---- my player
    Body body() override;
    Vec3 feet() override;
    void darken(bool dark) override;
    void move_to(const Pose&) override;

    // ---- the kit, lessons
    void carried(std::vector<ThingId>& out) override;
    void lying_about(std::vector<ThingId>& out) override;
    /// What is in his hands is none of the things that this scene puts out.
    void he_has_brought_this();
    void destroy(ThingId) override;
    bool lesson_runs() override;
    void end_lesson() override;

private:
    struct OnCourse final : TargetPort {
        explicit OnCourse(GamePort& port) : port(port) {}
        bool read(int target, Look& out) override;
        void show(int target, const Look&, bool hit) override;
        GamePort& port;
    } on_course_;

    Parts& parts_;
    double led_away_until_ = 0;  // the game takes my player to the lobby after his own challenge
};

}  // namespace coop::ranges::glue
