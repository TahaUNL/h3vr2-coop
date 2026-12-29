// Levers, and loot containers with their lids and latches: moved by my hand, or shown as somebody else moves them.
#pragma once

#include <map>

#include "game/content.hpp"
#include "game/world/glue/things.hpp"
#include "mod/work.hpp"

namespace game {
struct ContainerHingedLid;
struct GameObject;
struct Interactable;
struct Rigidbody;
struct Transform;
}  // namespace game

namespace coop::world::glue {

class Hands {
public:
    Hands(Parts& parts, Things& things) : parts_(parts), things_(things) {}
    ~Hands() { clear(); }

    /// After the survey: the crates of the host are there already.
    void scene_stands();
    void clear();

    // ---- HandPort
    bool held(int number);
    float where(int number);
    void drive(int number, float where);
    void release(int number);
    void open_hand(int number);
    u8 latches(int number);
    void open_latches(int number, u8 latches, bool instantly);

    // ---- CratePort
    CrateInfo crate(int number);
    void build(int number, const CrateInfo& info);
    bool built(int number);
    void remove(int number);
    void put_out_loot(int number);

private:
    struct Lever {
        bool driven = false;
        float spring = 0;      // as it was
        bool acts = true;
    };
    struct Crate {
        il2::Handle<::game::GameObject> root;
        il2::Handle<::game::ContainerHingedLid> lid;  // none: a container that is always open
        il2::Handle<::game::Rigidbody> body;          // of the lid
        il2::Handle<::game::Transform> at;
        Quat shut;                                    // local rotation when it is shut
        Vec3 axis;
        float from = 0, to = 0;                       // degrees: shut and open
        bool driven = false;
        float asked = -1;                             // where it was put last, and for how many frames
        int frames = 0;
        // while it is being built
        content::Prefab prefab;
        mod::JobId job = 0;
        int made_at = -1;                             // frame
        bool given_up = false;
    };
    ::game::Interactable* handle_of(int number);
    void take_measure(Crate& c);
    Crate* crate_of(int number) {
        const auto it = crates_.find(number);
        return it == crates_.end() ? nullptr : &it->second;
    }
    bool step(int number, const CrateInfo& info);

    Parts& parts_;
    Things& things_;
    std::map<int, Lever> levers_;  // those that were ever driven
    std::map<int, Crate> crates_;
};

}  // namespace coop::world::glue
