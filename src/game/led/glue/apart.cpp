// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.PhysicsModule/Collider.hpp"
#include "gen/UnityEngine.PhysicsModule/Physics.hpp"
#include "il2/il2.hpp"

#include "game/led/glue/apart.hpp"

#include <algorithm>

#include "base/mutation.hpp"

namespace coop::led::glue {

namespace g = ::game;

void Apart::part(Pair& p, g::Transform* a, g::Transform* b) {
    auto* theirs = il2::get_components<g::Collider>(b, il2::kChildren);
    for (g::Collider* x : *il2::get_components<g::Collider>(a, il2::kChildren)) {
        if (x->get_isTrigger()) continue;
        for (g::Collider* y : *theirs) {
            if (y->get_isTrigger() || g::Physics::GetIgnoreCollision(x, y)) continue;
            g::Physics::IgnoreCollision(x, y, true);
            p.shapes.emplace_back(x, y);
        }
    }
}

void Apart::meet(Pair& p) {
    for (const auto& [x, y] : p.shapes)
        if (x.live() && y.live()) g::Physics::IgnoreCollision(x.get(), y.get(), false);
}

void Apart::keep(std::span<const Side> sides) {
    for (Pair& p : pairs_) p.wanted = false;
    for (size_t i = 0; i < sides.size(); i++)
        for (size_t k = i + 1; k < sides.size(); k++) {
            const Side &a = sides[i], &b = sides[k];
            if (a.who == b.who || (!a.led && !b.led) || a.top == b.top || COOP_MUT("two_swords_meet")) continue;
            const auto known = std::ranges::find_if(pairs_, [&](const Pair& p) { return p.a == a.top && p.b == b.top; });
            if (known != pairs_.end()) {
                known->wanted = true;
                if ((known->a_open == a.open && known->b_open == b.open) || COOP_MUT("he_bumps_into_an_open_bag")) continue;
                meet(*known);
                known->shapes.clear();
                known->a_open = a.open, known->b_open = b.open;
                part(*known, a.top, b.top);
                continue;
            }
            Pair& p = pairs_.emplace_back();
            p.a = a.top, p.b = b.top, p.a_open = a.open, p.b_open = b.open, p.wanted = true;
            part(p, a.top, b.top);
        }
    std::erase_if(pairs_, [](Pair& p) {
        if (p.wanted) return false;
        meet(p);
        return true;
    });
}

}  // namespace coop::led::glue
