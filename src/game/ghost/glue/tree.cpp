#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "il2/il2.hpp"

#include "game/ghost/glue/tree.hpp"

namespace coop::ghost::glue {

Handle number(::game::GameObject* object) { return il2::alive(object) ? number(object->get_transform()) : 0; }
Handle number(::game::Component* component) { return il2::alive(component) ? number(component->get_transform()) : 0; }

void GameTree::also(::game::GameObject* root) {
    kept_.emplace_back(il2::get_components<::game::Transform>(root, il2::kChildren | il2::kInactiveToo));
}
void GameTree::also(::game::Transform* root) { also(root->get_gameObject()); }

Handle GameTree::parent(Handle h) { return number(il2::fast::parent(transform(h))); }
int GameTree::children(Handle h) { return il2::fast::child_count(transform(h)); }
Handle GameTree::child(Handle h, int index) { return number(il2::fast::child(transform(h), index)); }
std::string GameTree::name(Handle h) { return il2::name_of(transform(h)); }

void GameTree::read(Handle h, Pose& local, Vec3& scale, bool& active) {
    ::game::Transform* t = transform(h);
    local = il2::fast::local_pose(t);
    scale = il2::fast::local_scale(t);
    active = il2::fast::active_self(t->get_gameObject());
}

}  // namespace coop::ghost::glue
