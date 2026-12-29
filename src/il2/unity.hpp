// Helpers for Unity objects, built on the engine's methods that take a System.Type (the generic ones
// have no code of their own for our types).
//
//     auto* skinner = il2::get_component<game::SosigSkinner>(body->get_gameObject());
//     for (game::Renderer* r : *il2::get_components<game::Renderer>(root, il2::kInactiveToo | il2::kChildren)) ...
#pragma once

#include "il2/collections.hpp"

namespace game {
struct GameObject;
struct ScriptableObject;
struct Transform;
}  // namespace game

namespace il2 {

enum SearchFlags : u8 { kChildren = 1, kInactiveToo = 2 };
constexpr SearchFlags operator|(SearchFlags a, SearchFlags b) { return SearchFlags(u8(a) | u8(b)); }

namespace detail {
Object* get_component(const Object* from, SystemType* type);
Object* get_component_near(const Object* from, SystemType* type, bool parents, bool inactive_too);
Object* get_components(const Object* from, SystemType* type, SearchFlags flags);
Object* add_component(const Object* to, SystemType* type);
Object* find_objects(SystemType* type, bool inactive_too);
Object* find_loaded(SystemType* type);
Object* instantiate(const Object* original, const Object* parent, bool world_position_stays);
Object* create_scriptable(SystemType* type);
}  // namespace detail

/// The first component of type T on the object itself; null when there is none. `from` is a
/// GameObject or any component; T may be an interface of the game.
template <class T>
T* get_component(const Object* from) {
    return reinterpret_cast<T*>(detail::get_component(from, type_object<T>()));
}
/// The first one on the object or below it (depth first).
template <class T>
T* get_component_in_children(const Object* from, bool inactive_too = false) {
    return reinterpret_cast<T*>(detail::get_component_near(from, type_object<T>(), false, inactive_too));
}
/// The first one on the object or above it.
template <class T>
T* get_component_in_parent(const Object* from, bool inactive_too = false) {
    return reinterpret_cast<T*>(detail::get_component_near(from, type_object<T>(), true, inactive_too));
}
/// All of them; never null. The array keeps them alive, a std::vector of pointers would not.
template <class T>
Array<T*>* get_components(const Object* from, SearchFlags flags = SearchFlags(0)) {
    return reinterpret_cast<Array<T*>*>(detail::get_components(from, type_object<T>(), flags));
}
template <class T>
T* add_component(const Object* to) {
    return reinterpret_cast<T*>(detail::add_component(to, type_object<T>()));
}

/// All objects of a type in the loaded scenes, in no order. Slow: not every frame.
template <class T>
Array<T*>* find_objects(bool inactive_too = false) {
    return reinterpret_cast<Array<T*>*>(detail::find_objects(type_object<T>(), inactive_too));
}
/// Everything of a type in memory: assets, prefabs and hidden objects too. Slower still.
template <class T>
Array<T*>* find_loaded(){
    return reinterpret_cast<Array<T*>*>(detail::find_loaded(type_object<T>()));
}

/// A copy of an object or prefab. Under an inactive parent nothing of it runs until it is moved out. Throws when the
/// parent has been destroyed.
template <class T>
T* instantiate(T* original, game::Transform* parent = nullptr, bool world_position_stays = false) {
    return reinterpret_cast<T*>(detail::instantiate(original, reinterpret_cast<const Object*>(parent), world_position_stays));
}
template <class T>
T* create_scriptable() {
    return reinterpret_cast<T*>(detail::create_scriptable(type_object<T>()));
}
/// At the end of the frame, as Object.Destroy does. Null and destroyed objects are ignored.
void destroy(const UnityBase* o);
/// At once; for objects of our own that must be gone before the next line.
void destroy_now(const UnityBase* o);

/// Object.name; empty for null and destroyed objects.
std::string name_of(const UnityBase* o);

}  // namespace il2
