#include "il2/unity.hpp"

namespace il2 {

namespace {

constexpr const char* kCore = "UnityEngine.CoreModule.dll";

struct Unity {
    IL2_CLASS object = class_slot(kCore, "UnityEngine", "Object");
    IL2_CLASS component = class_slot(kCore, "UnityEngine", "Component");
    IL2_CLASS game_object = class_slot(kCore, "UnityEngine", "GameObject");
    IL2_CLASS resources = class_slot(kCore, "UnityEngine", "Resources");
    IL2_CLASS scriptable = class_slot(kCore, "UnityEngine", "ScriptableObject");

    IL2_METHOD get_game_object = {&component, "get_gameObject", "", "UnityEngine.GameObject", nullptr, 0};
    IL2_METHOD get_component = {&game_object, "GetComponent", "System.Type", "UnityEngine.Component", nullptr, 0};
    IL2_METHOD in_children = {&game_object, "GetComponentInChildren", "System.Type,System.Boolean", "UnityEngine.Component", nullptr, 0};
    IL2_METHOD in_parent = {&game_object, "GetComponentInParent", "System.Type,System.Boolean", "UnityEngine.Component", nullptr, 0};
    IL2_METHOD get_components = {&game_object, "GetComponentsInternal",
                                 "System.Type,System.Boolean,System.Boolean,System.Boolean,System.Boolean,System.Object", "System.Array", nullptr, 0};
    IL2_METHOD add_component = {&game_object, "AddComponent", "System.Type", "UnityEngine.Component", nullptr, 0};
    IL2_METHOD find_objects = {&object, "FindObjectsByType", "System.Type,UnityEngine.FindObjectsInactive,UnityEngine.FindObjectsSortMode",
                               "UnityEngine.Object[]", nullptr, kStatic};
    IL2_METHOD find_loaded = {&resources, "FindObjectsOfTypeAll", "System.Type", "UnityEngine.Object[]", nullptr, kStatic};
    IL2_METHOD instantiate = {&object, "Instantiate", "UnityEngine.Object", "UnityEngine.Object", nullptr, kStatic};
    IL2_METHOD instantiate_under = {&object, "Instantiate", "UnityEngine.Object,UnityEngine.Transform,System.Boolean", "UnityEngine.Object", nullptr, kStatic};
    IL2_METHOD create_instance = {&scriptable, "CreateInstance", "System.Type", "UnityEngine.ScriptableObject", nullptr, kStatic};
    IL2_METHOD destroy = {&object, "Destroy", "UnityEngine.Object", "System.Void", nullptr, kStatic};
    IL2_METHOD destroy_now = {&object, "DestroyImmediate", "UnityEngine.Object", "System.Void", nullptr, kStatic};
    IL2_METHOD get_name = {&object, "get_name", "", "System.String", nullptr, 0};
};

/// The GameObject itself, or the one a component sits on.
const Object* game_object_of(const Object* from) {
    if (from == nullptr) throw Error(Error::Kind::NullObject, "looking for a component on null");
    if (from->klass == (Unity::game_object.klass ? Unity::game_object.klass : resolve(Unity::game_object))) return from;
    return invoke(Unity::get_game_object, from, nullptr);
}

}  // namespace

Object* detail::get_component(const Object* from, SystemType* type) {
    void* args[] = {type};
    return invoke(Unity::get_component, game_object_of(from), args);
}

Object* detail::get_component_near(const Object* from, SystemType* type, bool parents, bool inactive_too) {
    void* args[] = {type, &inactive_too};
    return invoke(parents ? Unity::in_parent : Unity::in_children, game_object_of(from), args);
}

Object* detail::get_components(const Object* from, SystemType* type, SearchFlags flags) {
    bool typed_array = true, children = flags & kChildren, inactive = !children || (flags & kInactiveToo), reverse = false;
    void* args[] = {type, &typed_array, &children, &inactive, &reverse, nullptr};
    Object* found = invoke(Unity::get_components, game_object_of(from), args);
    return found ? found : static_cast<Object*>(api.array_new(resolve(Unity::component), 0));
}

Object* detail::add_component(const Object* to, SystemType* type) {
    void* args[] = {type};
    Object* added = invoke(Unity::add_component, game_object_of(to), args);
    if (added == nullptr) fail("the component could not be added (another one of its kind is there already, or it is abstract)");
    return added;
}

Object* detail::find_objects(SystemType* type, bool inactive_too) {
    i32 inactive = inactive_too, unsorted = 0;
    void* args[] = {type, &inactive, &unsorted};
    return invoke(Unity::find_objects, nullptr, args);
}

Object* detail::find_loaded(SystemType* type) {
    void* args[] = {type};
    return invoke(Unity::find_loaded, nullptr, args);
}

Object* detail::instantiate(const Object* original, const Object* parent, bool world_position_stays) {
    // To C# a destroyed object equals null: it would put the copy into the scene, awake.
    if (parent && !alive(parent) && !COOP_MUT("destroyed_parent_ignored"))
        throw Error(Error::Kind::DeadObject, "instantiate below a destroyed " + class_name(parent));
    void* args[] = {const_cast<Object*>(original), const_cast<Object*>(parent), &world_position_stays};
    return invoke(parent ? Unity::instantiate_under : Unity::instantiate, nullptr, args);
}

Object* detail::create_scriptable(SystemType* type) {
    void* args[] = {type};
    return invoke(Unity::create_instance, nullptr, args);
}

void destroy(const UnityBase* o) {
    if (!alive(o)) return;
    void* args[] = {const_cast<UnityBase*>(o)};
    invoke(Unity::destroy, nullptr, args);
}

void destroy_now(const UnityBase* o) {
    if (!alive(o)) return;
    void* args[] = {const_cast<UnityBase*>(o)};
    invoke(Unity::destroy_now, nullptr, args);
}

std::string name_of(const UnityBase* o) {
    return alive(o) ? to_utf8(reinterpret_cast<String*>(invoke(Unity::get_name, o, nullptr))) : std::string();
}

}  // namespace il2
