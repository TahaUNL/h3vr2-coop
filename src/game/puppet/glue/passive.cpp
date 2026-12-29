#include "gen/UnityEngine.CoreModule/Behaviour.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/MonoBehaviour.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.PhysicsModule/Collider.hpp"
#include "gen/UnityEngine.PhysicsModule/Joint.hpp"
#include "gen/UnityEngine.PhysicsModule/Rigidbody.hpp"
#include "gen/UnityEngine.UIModule/Canvas.hpp"

#include "game/puppet/glue/common.hpp"
#include "game/puppet/glue/passive.hpp"

namespace coop::puppet::glue {

namespace {

constexpr il2::SearchFlags kAll = il2::kChildren | il2::kInactiveToo;

/// Goes with its scene, like everything that is made under it.
il2::Handle<::game::GameObject>& the_room() {
    static il2::Handle<::game::GameObject> room;
    return room;
}
::game::Transform* bedroom() {
    il2::Handle<::game::GameObject>& room = the_room();
    if (!room.live()) {
        ::game::GameObject* made = ::game::GameObject::New("coop asleep");
        made->SetActive(false);
        room = il2::Handle<::game::GameObject>(made);
    }
    return room->get_transform();
}

/// Unity refuses to take out what another component on the same object needs, and complains about it. Those that need
/// others stand behind them.
template <class T, class Keep>
void take_out(::game::GameObject* copy, Keep&& keep) {
    for (int round = 0; round < 6; round++) {
        auto* all = il2::get_components<T>(copy, kAll);
        bool left = false;
        for (int i = int(all->size()) - 1; i >= 0; i--) {
            T* one = (*all)[i];
            if (!il2::alive(one) || keep(one)) continue;
            il2::destroy_now(one);
            left |= il2::alive(one);
        }
        if (!left) return;
    }
    COOP_WARN("puppet: something of %s could not be taken out", il2::name_of(copy).c_str());
}

}  // namespace

void clear_the_bedroom() {
    if (::game::GameObject* room = the_room().live()) il2::destroy(room);
    the_room().reset();
}

::game::GameObject* sleeping_copy(::game::GameObject* prefab, const char* name) {
    if (!il2::alive(prefab)) il2::fail("there is no prefab for %s", name);
    ::game::GameObject* copy = il2::instantiate(prefab, bedroom());
    if (!il2::alive(copy)) il2::fail("%s could not be copied", il2::name_of(prefab).c_str());
    copy->set_name(name);
    return copy;
}

void wake(::game::Transform* copy, ::game::Transform* parent) { il2::fast::set_parent(copy, parent, false); }

void strip(::game::GameObject* copy, bool (*keep)(const il2::Object*)) {
    take_out<::game::MonoBehaviour>(copy, [keep](const ::game::MonoBehaviour* m) { return keep(m); });
    take_out<::game::Joint>(copy, [](const ::game::Joint*) { return false; });
    take_out<::game::Rigidbody>(copy, [](const ::game::Rigidbody*) { return false; });
    take_out<::game::Collider>(copy, [](::game::Collider* c) { return !c->get_isTrigger(); });
    // Labels of bags; what writes them is gone.
    for (::game::Canvas* c : *il2::get_components<::game::Canvas>(copy, kAll)) c->get_gameObject()->SetActive(false);
}

void set_layer(::game::GameObject* object, int layer) {
    for (::game::Transform* t : *il2::get_components<::game::Transform>(object, kAll)) t->get_gameObject()->set_layer(layer);
}

}  // namespace coop::puppet::glue
