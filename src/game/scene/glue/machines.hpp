// Tubes and grinders where the scene has none: a tube of his own for every guest, a grinder that rises under whoever
// is fetched, here and in the picture of the others. They are copies of a complete set that stands in a storage room
// of the game (docs/SCENES.md, 2; map 11, 9). Those of the scene itself cannot be copied: their meshes are melted into
// the scene's.
#pragma once

#include <array>
#include <optional>

#include "base/math.hpp"
#include "game/content/loading.hpp"
#include "game/run/run_state.hpp"
#include "il2/runtime.hpp"

namespace game {
struct GameObject;
struct IPlayingSound;
struct SosigExtruder;
struct SosigExtruder_SosigOrder;
struct SosigGrinder;
struct Transform;
}  // namespace game

namespace coop::scene {
class Show;
}

namespace coop::scene::glue {

class Machines {
public:
    /// Once per frame. `wanted`: somebody will need one: the set is loaded in the background, once and for ever.
    void frame(double now, bool wanted);
    /// Nobody needs our models while the mod sleeps. Once per frame until it is true: what is on its way has to arrive first.
    bool give_models_back();
    bool ready() const { return tube_model_ && grinder_model_; }

    /// The scene is gone, and everything of ours with it.
    void new_scene();
    /// Nobody else is here any more: only the tube that my player came out of stays.
    void alone();

    // ---- tubes
    /// The game wants to use this one, or has used it.
    void stock_wants(::game::SosigExtruder* tube);
    /// The scene's own tube for my player. Null: it has none.
    ::game::SosigExtruder* stock();
    bool ours(::game::SosigExtruder* tube) const;
    /// Every guest's own tube stands in every machine's scene. One is made per frame at most.
    void keep_tubes(const run::Places& places);
    /// The one with this exit; made at once if it has to be. Null: there is nothing to make it from.
    ::game::SosigExtruder* tube_at(const Pose& exit);
    /// The game's own function has run on it.
    void used(::game::SosigExtruder* tube);
    bool in_tube() const;
    /// Which way my player looks who has just come out. Nothing: out of none that is known.
    std::optional<float> way_out() const;
    /// An enemy comes out of the scene's tube.
    bool enemy_in_stock();
    /// The game was about to let this one out of a tube. False: it is another one, let it.
    bool keep_waiting(::game::SosigExtruder* tube, const ::game::SosigExtruder_SosigOrder& order);
    /// Where a tube lets out; +z is away from its back.
    static Pose exit_of(::game::SosigExtruder* tube);
    /// The same of the tube in which somebody hangs with his feet there, or of the one whose opening is there. Nothing: there is none.
    static std::optional<Pose> exit_over(Vec3 feet);
    /// The same of the one of the scene that is nearest to a tube of ours with this opening.
    std::optional<Pose> scenes_own_beside(Vec3 exit) const;

    // ---- my grinder
    /// One that stands under these feet, else one of ours that rises there. Null: neither.
    ::game::SosigGrinder* grinder_for(const Pose& feet);
    /// The game's own function has run on it.
    void used(::game::SosigGrinder* grinder);
    bool grinding() const;

    // ---- what others do
    /// Once per frame for each: his grinder, the sound and the spray of his tube.
    void show(int peer, Show& show, const Pose& feet);
    void hide(int peer);

private:
    struct Grinder {
        il2::Handle<::game::GameObject> object;
        il2::Handle<::game::SosigGrinder> machine;
        il2::Handle<::game::IPlayingSound> sound;
        float height = 0;     // of all its parts, against where they belong
        bool stands = false, howls = false;
    };
    struct Tube {
        il2::Handle<::game::SosigExtruder> machine;
        Pose exit;
    };

    void load(bool wanted);
    ::game::GameObject* copy(::game::GameObject* model);
    ::game::SosigExtruder* find_tube(const Pose& exit);
    static void remove(Tube& tube);
    bool stand(Grinder& g, const Pose& feet, float height);
    static void lift(Grinder& g, float height);
    static void take_away(Grinder& g);
    static void howl(Grinder& g);
    static void fall_silent(il2::Handle<::game::IPlayingSound>& loop);

    content::Loading room_;
    int source_ = 0;  // which of the two rooms
    il2::Handle<::game::GameObject> tube_model_, grinder_model_;

    il2::Handle<::game::GameObject> bench_;  // inactive: what is copied under it sleeps
    il2::Handle<::game::SosigExtruder> stock_, used_tube_;
    bool looked_for_stock_ = false;
    il2::Handle<::game::SosigGrinder> used_grinder_;
    std::array<Tube, size_t(rep::kMaxPeers)> tubes_;
    Grinder mine_;
    double now_ = 0, mine_since_ = 0;
    std::array<Grinder, size_t(rep::kMaxPeers)> theirs_;
    struct Birth {
        il2::Handle<::game::SosigExtruder> tube;
        il2::Handle<::game::IPlayingSound> sound;
    };
    static void over(Birth& birth);
    std::array<Birth, size_t(rep::kMaxPeers)> births_;  // of the tube that lets him out
};

}  // namespace coop::scene::glue
