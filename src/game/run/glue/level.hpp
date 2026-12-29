// What a level of a run has besides its rooms: the exits, the loot station beside them, the gate before the way home,
// and the save flags that decide about its layout.
#pragma once

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/math.hpp"
#include "game/scene/port.hpp"
#include "il2/runtime.hpp"

namespace game {
struct DamageSummary;
struct GameObject;
struct ItemDestroyerGate;
struct LaserGridRandomizer;
struct PneumaticStation;
struct RandomPlacement;
struct RoomInstance;
struct SosigGrinder;
struct TrappedNPC;
}  // namespace game

namespace coop::run::glue {

class Level {
public:
    Level();
    ~Level();

    void new_scene();
    /// The mod sleeps from now on, and may wake up in the same scene.
    void look_again();
    /// Once per frame, when the level is built: finds its things. True: just now.
    bool look_around();

    // ---- while it is generated
    /// FlagManager.GetFlagValue has answered this.
    void flag_was_asked(const std::string& flag, i32 value) { asked_[flag] = value; }
    /// Those that the layout of the run's level depends on: as its generator was told them, else as the level that stands shows it, else as they are in his
    /// save now.
    std::vector<scene::FlagInfo> flags() const;
    /// What his save says, whatever a generator is told at this moment. Nothing: nobody can be asked (between two scenes), or this game does not have it.
    static std::optional<i32> in_his_save(std::string_view flag);

    /// They have no seed yet. They begin when they get it.
    void lasers_wait(::game::LaserGridRandomizer* lasers) { lasers_.emplace_back(lasers); }
    /// True once: they have waited.
    bool lasers_waited(::game::LaserGridRandomizer* lasers);
    /// What grows on an infected turret finds its places by lot when the turret wakes up, before it has a seed. With this one it finds the same ones on every machine.
    void give_seed(::game::RandomPlacement* growths);

    // ---- the start room
    /// Once per frame, while the level is played: with how much the container comes that brings what everybody is given in the first level.
    void look_at_the_start();
    /// See Port::set_untouched().
    bool set_untouched() const;

    // ---- who was locked up in it
    /// The flags of those who are free.
    std::vector<std::string> freed() const;
    /// Nearer than ten metres to him.
    bool stands_by(std::string_view flag, Vec3 head) const;

    // ---- the way out
    /// He stands in the room with the exits, or beside one of them.
    bool at_exit(Vec3 feet) const;
    /// Where the way through this grinder leads. Nothing: it is none of the exits.
    static std::optional<Exit> exit_of(::game::SosigGrinder* grinder);
    scene::LootTube loot_tube() const;
    void send_off_loot();
    /// It stands, and it works.
    bool has_gate() const;
    void pass_gate();
    /// In every frame in which it must not take anything from him, wherever he stands.
    void gates_wait();

    // ---- the end, as the game writes it
    static void finish(const Exit& exit);
    void lose();
    /// The game was about to end the run because my player has died, by this.
    void died(const ::game::DamageSummary& by);

private:
    std::map<std::string, i32> asked_;
    std::vector<il2::Handle<::game::LaserGridRandomizer>> lasers_;
    void put_the_growths_right();

    bool looked_ = false;
    bool seeded_ = false;  // the mod was awake when this level was made
    std::vector<il2::Handle<::game::RoomInstance>> exit_rooms_;
    std::vector<Vec3> exits_;  // where their grinders are
    std::vector<std::pair<std::string, il2::Handle<::game::TrappedNPC>>> locked_up_;  // by his flag
    std::vector<il2::Handle<::game::PneumaticStation>> stations_;
    struct Gate {
        il2::Handle<::game::ItemDestroyerGate> gate;
        il2::Handle<::game::GameObject> object;
        ::game::ItemDestroyerGate* working() const;  // null: gone or switched off
    };
    std::vector<Gate> gates_;
    std::unique_ptr<::game::DamageSummary> last_death_;
    std::optional<int> brought_;  // things in it when it opened. Nothing: it has not come yet
};

}  // namespace coop::run::glue
