// The people whom this machine's own game has made, by the places where they stand (SosigNPCSpawner). There are at most six of them in a scene.
#pragma once

#include "il2/il2.hpp"

#include <memory>
#include <vector>

#include "game/enemies/people.hpp"
#include "game/enemies/wire.hpp"

namespace game {
struct Sosig;
struct SosigNPCSpawner;
}  // namespace game

namespace coop::enemies::glue {

class OwnPeople {
public:
    struct One {
        il2::Handle<::game::SosigNPCSpawner> place;
        i32 seed = 0;  // who stands there
        il2::Handle<::game::Sosig> he;
        bool touched = false;  // about him: afterwards(). Whom my player has hurt alone is not touched
    };

    /// Whoever has this seed, if his place is switched on. Null: he is not one of mine. His picture keeps it, for the place can go before that.
    std::shared_ptr<One> find(i32 seed);
    /// The body that stands there, if the game has finished it and nothing else is moving it: a tube, a grinder. Null: not now.
    static ::game::Sosig* stands_there(One&);
    /// In whose place he has been made. Null: in nobody's. Also one who is gone.
    static ::game::SosigNPCSpawner* place_of(const ::game::Sosig*);
    static i32 seed_of(::game::SosigNPCSpawner*);
    /// Somebody of them who is not lent to the picture of anybody has the middle of his body so near to this place, standing, lying or dead.
    static bool alone_near(Vec3 at, float within);

    /// Host: those who stood somewhere and are gone for good, as they are to be told. Whoever has left through a grinder is none of them.
    static void missing(std::vector<EnemyInfo>&);

    /// Somebody else comes in his place in this very moment, alive, whole and dressed, and nobody ever finds it empty. False: nobody came, and he stays.
    bool exchange(One&, ::game::Sosig* old);
    /// The session or the feature is over, and nobody of them is a picture any more: everybody who was touched is exchanged.
    void session_over();
    void scene_leaving() { all_.clear(); }
    int exchanged() const { return exchanged_; }

private:
    void look();

    std::vector<std::shared_ptr<One>> all_;
    int exchanged_ = 0;
};

/// This is the hub: whoever is over here is only for this session.
bool in_the_hub();

}  // namespace coop::enemies::glue
