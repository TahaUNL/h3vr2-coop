#include "gen/Footlong/CompoundRigidbody.hpp"
#include "gen/Footlong/ContainerHingedLid.hpp"
#include "gen/Footlong/Door.hpp"
#include "gen/Footlong/HandCollider.hpp"
#include "gen/Footlong/Player.hpp"
#include "gen/Footlong/SerializableObjectRoot.hpp"
#include "gen/Footlong/Sosig.hpp"
#include "gen/Footlong/Weenie.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.PhysicsModule/Collider.hpp"
#include "gen/UnityEngine.PhysicsModule/Rigidbody.hpp"
#include "game/items/glue/loose.hpp"

#include "game/items/glue/things.hpp"
#include "game/puppet/puppet.hpp"
#include "il2/fast.hpp"
#include "il2/il2.hpp"

namespace coop::items {

namespace g = ::game;

namespace {

template <class T>
bool belongs_to(const il2::Object* part) {
    return il2::get_component_in_parent<T>(part, true) != nullptr;
}

/// Items look after themselves, whoever lives is stopped by the pictures (BODIES.md, 1), and with his hands my player strikes them.
bool somebodys(g::Rigidbody* body) {
    return belongs_to<g::SerializableObjectRoot>(body) || belongs_to<g::CompoundRigidbody>(body) || belongs_to<g::Sosig>(body) || belongs_to<g::Weenie>(body) ||
           (belongs_to<g::HandCollider>(body) && !COOP_MUT("he_strikes_nobody")) || belongs_to<g::Player>(body);
}

/// A lid that is held fast now will be loose: its last latch opens, or somebody lets go of it. A door that moves now has to feel who stands in it.
bool can_be_pushed(g::Rigidbody* body) {
    if (il2::fast::kinematic(body)) return belongs_to<g::ContainerHingedLid>(body) && !COOP_MUT("latched_lids_are_kicked");
    return !belongs_to<g::Door>(body) || COOP_MUT("doors_close_through_him");
}

}  // namespace

void Loose::let_players_pass() {
    give_back();
    if (COOP_MUT("lids_are_kicked")) return;
    for (g::Rigidbody* body : *il2::find_objects<g::Rigidbody>(true)) look_at(body);
}

void Loose::let_players_pass(const g::GameObject* root) {
    for (g::Rigidbody* body : *il2::get_components<g::Rigidbody>(root, il2::kChildren | il2::kInactiveToo)) look_at(body);
}

void Loose::look_at(g::Rigidbody* body) {
    if (!can_be_pushed(body) || things_.of(body) || somebodys(body)) return;
    for (g::Collider* shape : *il2::get_components<g::Collider>(body, il2::kChildren | il2::kInactiveToo)) {
        // The engine itself does not know whose it is while the room is switched off.
        if (shape->get_isTrigger() || il2::get_component_in_parent<g::Rigidbody>(shape, true) != body) continue;
        puppet::let_players_pass(shape, puppet::Passes::Lies, true);
        shapes_.emplace_back(shape);
    }
}

void Loose::give_back() {
    if (!COOP_MUT("lids_stay_open_to_all"))
        for (const auto& shape : shapes_)
            if (g::Collider* one = shape.live()) puppet::let_players_pass(one, puppet::Passes::Lies, false);
    shapes_.clear();
}

}  // namespace coop::items
