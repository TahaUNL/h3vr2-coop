// What a level has put there loose and nobody can own: the lid of a crate, a doll on its spring, a chair, a button. In the game its player's body moves none
// of it, so the pictures of the other players go through it as through a thing that lies there (docs/ITEMS.md, 5).
#pragma once

#include <vector>

#include "il2/runtime.hpp"

namespace game {
struct Collider;
struct GameObject;
struct Rigidbody;
}

namespace coop::items {

class Things;

class Loose {
public:
    explicit Loose(const Things& things) : things_(things) {}
    /// Of the scene that stands. Goes through all its bodies: once, when it is finished.
    void let_players_pass();
    /// Of something that has come into it since.
    void let_players_pass(const ::game::GameObject* root);
    /// Everything is as the game has made it.
    void give_back();
    int size() const { return int(shapes_.size()); }

private:
    void look_at(::game::Rigidbody*);

    const Things& things_;
    std::vector<il2::Handle<::game::Collider>> shapes_;
};

}  // namespace coop::items
