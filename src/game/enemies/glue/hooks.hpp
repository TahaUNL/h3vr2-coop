// Everything that the module attaches to the game's code. On the host the hooks note what cannot be seen afterwards and open
// the eyes of the game for the other players; on a guest they stop what comes from the host.
#pragma once

#include "il2/il2.hpp"

#include <unordered_map>

#include "game/enemies/client.hpp"
#include "game/enemies/glue/host_game.hpp"
#include "game/enemies/glue/level_crowd.hpp"
#include "game/enemies/host.hpp"
#include "game/enemies/people.hpp"
#include "game/enemies/players.hpp"
#include "il2/guard.hpp"

namespace game {
struct Collider;
struct NaniteCube;
struct PROccludable;
struct SecuritySystem;
struct Sosig;
struct SosigBehaviorGuard;
struct SosigBehaviorTriggerAlarm;
struct SosigBody;
struct SosigDamageRenderer;
struct SosigSpawnerGun;
}  // namespace game

namespace coop::enemies::glue {

class Hooks {
public:
    /// What the callbacks work with. The cores exist only while there is a session.
    struct Around {
        std::unique_ptr<Host>& host;
        std::unique_ptr<Client>& client;
        Players& players;
        GameHost& game;
        LevelCrowd& crowd;
        Strays& strays;
        std::vector<il2::Handle<::game::Sosig>>& strays_kept;  // for as long as `strays` names them
    };
    Hooks(Feature& feature, const Around& around) : feature_(feature), a_(around) {}

    void install();
    void frame_starts();
    /// The scene goes, or the session ends.
    void let_go();
    /// How often in this scene an enemy wanted to take something that was not the host's yet.
    int grabs_refused() const { return grabs_refused_; }

private:
    void install_spawns();
    void install_larger_levels();
    void install_ghosts();
    void install_tools();
    void install_wounds();
    void install_minds();
    void install_growths();
    void install_drones();
    void install_people();

    void wounded(::game::SosigDamageRenderer*, Vec3 from, float radius, Vec3 to, float to_radius, bool line, float damage, float deform);
    void bleeds(::game::SosigBody*, Vec3 at, Vec3 normal);
    bool gun_fires(::game::SosigSpawnerGun*, Vec3 at);
    bool stays_awake(::game::PROccludable*);
    bool runs_for_the_alarm(::game::SosigBehaviorTriggerAlarm*) const;
    void growth_breaks(::game::NaniteCube*);
    /// The people one can talk to who are the same person on all machines: who he is. Null: he is this machine's alone.
    std::optional<i32> common(::game::Sosig*) const;
    void keeps_watch(::game::SosigBehaviorGuard*);
    void they_look_by_chance();
    static bool is_me(::game::Collider*);

    Feature& feature_;
    Around a_;

    std::optional<i32> person_;   // the seed for the one who is being made
    Gaze gaze_;
    bool gun_is_making_ = false;  // a spawner gun of our own player
    bool growing_ = false;        // the chance of the game waits in chance_
    int grabs_refused_ = 0;
    bool popping_ = false;        // the wound of a growth that breaks: every machine paints it by itself
    const void* blames_ = nullptr;  // the mind of the one who dies now by the hand of a guest, until he has said so
    std::array<i32, 4> chance_{};

    /// How many come when an alarm rings, and on whose side they are, is another one for the moment in which they are sent.
    void send_our_wave(::game::SecuritySystem*);
    void give_back_the_wave();
    il2::Handle<::game::SecuritySystem> wave_;  // null: nothing to give back
    i32 stock_wave_ = 0, stock_side_ = 0;

    /// What the game may freeze because our own player cannot see it.
    struct Hidden {
        il2::Handle<::game::PROccludable> self;  // held, or its address could be another one's before the scene ends
        il2::Handle<::game::SosigBody> body;     // null: a drone, a button, a laser
        float asked = -1;
        bool near = false;
    };
    std::unordered_map<const void*, Hidden> hidden_;

    il2::Handle<il2::Array<::game::Collider*>> shapes_;  // of the players whom a saw touches; made when it is needed
};

}  // namespace coop::enemies::glue
