// The core and everything that connects it with the game, in one piece: the features "scene" and "run" share it.
#pragma once

#include <array>

#include "game/run/glue/larger.hpp"
#include "game/run/glue/level.hpp"
#include "game/run/glue/run_object.hpp"
#include "game/run/glue/score.hpp"
#include "game/scene/core.hpp"
#include "game/scene/glue/body.hpp"
#include "game/scene/glue/ghost.hpp"
#include "game/scene/glue/machines.hpp"
#include "game/scene/glue/watch.hpp"
#include "game/scene/glue/words.hpp"

namespace game {
struct SavedPlayerState;
}

namespace coop::scene::glue {

struct Stage;

/// What the core asks for, done with the game's own means. Whatever the game throws ends in the log.
class GamePort final : public Port {
public:
    explicit GamePort(Stage& stage) : s_(stage) {}

    Seen look() override;
    bool travel(std::string_view scene, Keep keep, bool health) override;
    void grind() override;
    void enter_tube(const run::Place* place) override;
    bool tube_busy() override;
    void put_down(const Pose& feet) override;
    void set_return_point(const Pose& feet) override;
    std::optional<Pose> own_tube() override;
    bool room_for_tube(const Pose& exit, const Pose& from) override;
    std::optional<Vec3> room_to_stand(Vec3 near_here, const Pose& from) override;
    bool things_are_his() override;
    bool lets_bring_things(const RunInfo& run) override;
    std::optional<RunInfo> read_run() override;
    u64 run_id() override;
    std::optional<LevelResult> read_result() override;
    std::vector<u8> explored() override;
    std::string missing(const WorldInfo& info) override;
    void build_run(const RunInfo& run) override;
    void set_stage(run::Stage stage) override;
    void clear_run() override;
    bool set_untouched() override;
    void send_off_loot() override;
    void pass_gate() override;
    std::shared_ptr<Earnings> earnings(const run::LevelId& here) override;
    bool give_back(Earnings& earned) override;
    Paid pay_out(Earnings& earned) override;
    void set_time(float seconds) override;
    void set_alarm() override;
    void finish_level(const run::Exit& exit) override;
    void lose_level() override;
    bool levels_grow() const override;
    i32 loadout_price(const RunInfo& run) override;
    i32 money() override;
    void pay(i32 amount) override;
    void lay_down(int deaths) override;
    void leave_cards() override;
    std::optional<Haunt> haunt() override;
    std::optional<Friend> friend_of(rep::PeerId peer) override;
    bool sees(Vec3 from, Vec3 to) override;
    std::optional<Pose> room_beside(Vec3 feet, Vec3 eyes, float yaw) override;
    void carry(const Pose& feet) override;
    void revive() override;
    void drop_everything() override;
    void keep_dead(bool on) override;
    void set_life(Life life, int deaths) override;
    run::Difficulty own_difficulty() override;
    run::Rules own_rules() const override { return rules; }
    void slow_down(float speed, float duration, float ease_in, float ease_out, float delay) override;
    Life life_of(rep::PeerId peer) override;
    int deaths_of(rep::PeerId peer) override;
    u64 lasting_id(rep::PeerId peer) override;
    std::optional<Pose> tube_over(rep::PeerId peer) override;
    std::optional<Pose> tube_at(const Pose& exit, bool beside) override;
    bool at_exit(rep::PeerId peer) override;
    letters::Name name_of(rep::PeerId peer) override;
    void say(std::string_view title, std::string_view text) override;
    bool has_read(std::string_view title, std::string_view text, bool briefly) override;
    bool day_counts(i32 day) override;
    bool had_day(i32 day) override;
    void leave_session(std::string_view why, bool his_doing, mod::session::Leave how) override;
    bool may_come_back() const override;
    bool offline() const override;
    bool can_be_saved(const RunInfo& run) override;
    std::string place_of(const RunInfo& run) override;
    std::optional<run::Values> own_people() override;
    Found found(int who) override;
    bool stands_by(int who) override;
    Bytes told_by(rep::PeerId peer) override;
    const std::vector<u8>* kept() override;
    void keep(std::vector<u8> runs) override;
    bool keep_in_the_hub() override;
    void take_out_of_the_hub() override;
    void settle_saves() override;
    void open_session() override;
    const mod::Note* noted() override;
    void note(mod::Note run) override;
    void forget_run(u64 run) override;
    void plays(u64 run) override;
    u64 joined_for() override;

    /// Player.SaveState: what the game is to take for the state of my player at this moment. Null: what he has on him.
    ::game::SavedPlayerState* state_to_save();
    void new_scene();

    run::Rules rules;  // of my player, whatever game runs (run::set_rules)

private:
    template <class F>
    bool safely(const char* what, F&& f);
    std::optional<Vec3> my_feet() const;

    Stage& s_;
    run::Difficulty difficulty_;  // the last one that the game has told
    struct AtExit {
        double looked = -1;
        bool is = false;
    };
    std::array<AtExit, size_t(rep::kMaxPeers)> at_exit_{};
    bool gate_passed_ = false;
    il2::Handle<::game::SavedPlayerState> state_to_save_;  // only while keep_in_the_hub() runs
    bool state_was_asked_ = false;
};

struct Stage {
    Feature& feature;  // of the module "scene": whoever has an error here is this one

    Watch watch;
    Body body;
    Ghost ghost;
    Machines machines;
    run::glue::RunObject run;
    run::glue::Level level;
    run::glue::Report report;
    run::glue::Score score;
    DeathScreen death_screen;
    ExitCall exit_call;
    GamePort port{*this};
    Core core{port};

    /// When another scene stands here, nothing of the old one counts any more. From hooks too: the scripts of a scene
    /// begin before the mod's next frame.
    void look();
    /// Of my player: his feet, and where he looks.
    Pose feet() const;
    /// The feature goes, and he may be in the middle of something: he is put back on his feet, where he can see.
    void let_go();
    /// Another core, which knows nothing of what the last one was in the middle of or has seen.
    void begin_anew();
};

/// Null as long as the feature "scene" does not work.
Stage* stage();
/// Also when it does not: which scene stands here is needed by everybody. Null before the mod has its features.
Stage* any_stage();
/// For the module.
Stage& make_stage(Feature& feature);

}  // namespace coop::scene::glue
