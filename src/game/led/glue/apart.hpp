// What the hand of a guest moves here belongs into his world, and for the host's player it is mostly not to be seen. So it goes through his hands and through what he has in
// them, and through what another guest moves here, as it does on the machines of all others.
#pragma once

#include <span>
#include <utility>
#include <vector>

#include "il2/runtime.hpp"
#include "rep/types.hpp"

namespace game {
struct Collider;
struct Transform;
}  // namespace game

namespace coop::led::glue {

class Apart {
public:
    /// The body of something, and whose it is.
    struct Side {
        ::game::Transform* top = nullptr;
        rep::PeerId who = rep::kNoPeer;
        bool led = false;
        bool open = false;  // a bag, with other shapes than when it is shut; and what the engine has been told about those that are switched off it forgets
    };
    /// Of these any two of different people do not meet from now on, if one of them is led at least; any other two do again.
    void keep(std::span<const Side>);

private:
    struct Pair {
        const void *a = nullptr, *b = nullptr;
        bool a_open = false, b_open = false;
        bool wanted = false;
        std::vector<std::pair<il2::Handle<::game::Collider>, il2::Handle<::game::Collider>>> shapes;
    };
    static void part(Pair&, ::game::Transform* a, ::game::Transform* b);
    static void meet(Pair&);
    std::vector<Pair> pairs_;
};

}  // namespace coop::led::glue
