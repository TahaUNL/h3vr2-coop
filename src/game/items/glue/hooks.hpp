// What the items attach to the game's code: where things come from, and what must not happen to a thing that is not my
// player's. The callbacks ask the core and never decide. Without a session everything but the births lets the game do what
// it wants.
#pragma once

#include <vector>

#include "game/items/core.hpp"
#include "game/items/glue/game_port.hpp"
#include "il2/guard.hpp"

namespace game {
struct Attachment;
struct AttachmentMount;
struct Collision;
struct GameObject;
struct InteractionHand;
struct Round;
struct RoundLoadTrigger;
}  // namespace game

namespace coop::items {

class Hooks {
public:
    Hooks(Feature& feature, Core& core, GamePort& port) : feature_(feature), core_(core), port_(port) {}
    void install();

    /// Things that were there before anybody watched: placed in the scene, or made while this feature was off.
    void look_around();
    /// At the start of a frame, before the game's scripts.
    void frame(double now);
    /// The session ends: what was asked of others is not asked any more.
    void forget();
    /// The scene goes.
    void leave_scene();

    void numbers(std::string& line) const;

private:
    void install_births();
    void install_sources();
    void install_joins();
    void install_touches();
    void install_the_rest();
    /// One after the other: what this game does not have must not keep the rest away.
    template <class F>
    void part(const char* what, F&& f) {
        guard(feature_, what, f);
    }

    // ---- where things come from
    void born(::game::GameObject*);
    template <class M, class F>
    void makes(Origin origin, F&& when);
    template <class M, class F>
    void comes_out_of(F&& part);

    // ---- what must be surely mine
    bool both_mine(::game::GameObject*, ::game::GameObject*);
    void ask_for_what_is_near();
    void load_again(double now);
    void attach_again(double now);
    /// `hand`: the one that has touched it, or -1.
    void touched(::game::Collision*, int hand);
    void push_on();
    void before_the_hub_collects();

    Feature& feature_;
    Core& core_;
    GamePort& port_;

    // For as long as a function of the game runs. When it throws nobody takes them off again: at the start of a frame
    // nothing runs.
    std::vector<Origin> made_as_;
    std::vector<const il2::Object*> out_of_;  // its arguments, which the game holds meanwhile

    /// Things of the scene that are switched off, until something switches them on.
    struct Sleeper {
        il2::Handle<::game::GameObject> object;
        Origin origin;
        u64 key;
    };
    std::vector<Sleeper> sleepers_;
    double look_at_sleepers_ = 0;

    /// The sights in a hand, looked up once for whatever it holds.
    struct InHand {
        il2::Handle<il2::Object> holds;
        int parts = 0;
        std::vector<il2::Handle<::game::Attachment>> sights;
    };
    InHand hands_[2];

    /// A round that touched something it fits into before both were surely mine. The game asks only once.
    struct Waiting {
        il2::Handle<::game::RoundLoadTrigger> into;
        il2::Handle<::game::Round> round;
        Vec3 at;  // of the round, seen from there
        double until;
    };
    std::vector<Waiting> waiting_;

    /// A sight that was let go of over a rail in the moment before the answer. It has not fallen far.
    struct Falling {
        il2::Handle<::game::Attachment> sight;
        il2::Handle<::game::AttachmentMount> mount;
        double until;
    };
    std::vector<Falling> falling_;

    /// A hand that has come gently and lies against somebody else's thing. The engine tells of a touch once, with the speed
    /// that it had then.
    struct Leans {
        Thing thing = 0;
        Vec3 at;         // the hand, when it came
        int behind = 0;  // for so many frames it has not been able to follow the controller
    };
    Leans leans_[2];

    int refused_ = 0, later_ = 0, pushed_ = 0;
};

}  // namespace coop::items
