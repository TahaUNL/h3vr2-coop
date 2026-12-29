#include "il2/fast.hpp"

namespace il2::fast {

namespace {

// Name of an engine function and its address. `self` is the engine's object, not the C# one;
// vectors and rotations travel by address, objects come back as GC handles.
#define ENGINE_FUNCTIONS(X)                                                                                                          \
    X(void, get_position, "Transform::get_position_Injected(System.IntPtr,UnityEngine.Vector3&)", (void*, Vec3*))                     \
    X(void, get_rotation, "Transform::get_rotation_Injected(System.IntPtr,UnityEngine.Quaternion&)", (void*, Quat*))                  \
    X(void, get_pose, "Transform::GetPositionAndRotation_Injected(System.IntPtr,UnityEngine.Vector3&,UnityEngine.Quaternion&)", (void*, Vec3*, Quat*)) \
    X(void, get_local_position, "Transform::get_localPosition_Injected(System.IntPtr,UnityEngine.Vector3&)", (void*, Vec3*))          \
    X(void, get_local_rotation, "Transform::get_localRotation_Injected(System.IntPtr,UnityEngine.Quaternion&)", (void*, Quat*))       \
    X(void, get_local_pose, "Transform::GetLocalPositionAndRotation_Injected(System.IntPtr,UnityEngine.Vector3&,UnityEngine.Quaternion&)", (void*, Vec3*, Quat*)) \
    X(void, get_local_scale, "Transform::get_localScale_Injected(System.IntPtr,UnityEngine.Vector3&)", (void*, Vec3*))                \
    X(void, get_lossy_scale, "Transform::get_lossyScale_Injected(System.IntPtr,UnityEngine.Vector3&)", (void*, Vec3*))                \
    X(void, put_position, "Transform::set_position_Injected(System.IntPtr,UnityEngine.Vector3&)", (void*, const Vec3*))               \
    X(void, put_rotation, "Transform::set_rotation_Injected(System.IntPtr,UnityEngine.Quaternion&)", (void*, const Quat*))            \
    X(void, put_pose, "Transform::SetPositionAndRotation_Injected(System.IntPtr,UnityEngine.Vector3&,UnityEngine.Quaternion&)", (void*, const Vec3*, const Quat*)) \
    X(void, put_local_position, "Transform::set_localPosition_Injected(System.IntPtr,UnityEngine.Vector3&)", (void*, const Vec3*))    \
    X(void, put_local_rotation, "Transform::set_localRotation_Injected(System.IntPtr,UnityEngine.Quaternion&)", (void*, const Quat*)) \
    X(void, put_local_pose, "Transform::SetLocalPositionAndRotation_Injected(System.IntPtr,UnityEngine.Vector3&,UnityEngine.Quaternion&)", (void*, const Vec3*, const Quat*)) \
    X(void, put_local_scale, "Transform::set_localScale_Injected(System.IntPtr,UnityEngine.Vector3&)", (void*, const Vec3*))          \
    X(i32, get_child_count, "Transform::get_childCount_Injected(System.IntPtr)", (void*))                                             \
    X(GcHandle, get_child, "Transform::GetChild_Injected(System.IntPtr,System.Int32)", (void*, i32))                                  \
    X(GcHandle, get_parent, "Transform::GetParent_Injected(System.IntPtr)", (void*))                                                  \
    X(void, put_parent, "Transform::SetParent_Injected(System.IntPtr,System.IntPtr,System.Boolean)", (void*, void*, bool))            \
    X(bool, get_active_self, "GameObject::get_activeSelf_Injected(System.IntPtr)", (void*))                                           \
    X(bool, get_active_in_hierarchy, "GameObject::get_activeInHierarchy_Injected(System.IntPtr)", (void*))                            \
    X(void, put_active, "GameObject::SetActive_Injected(System.IntPtr,System.Boolean)", (void*, bool))                                \
    X(void, body_position, "Rigidbody::get_position_Injected(System.IntPtr,UnityEngine.Vector3&)", (void*, Vec3*))                    \
    X(void, body_rotation, "Rigidbody::get_rotation_Injected(System.IntPtr,UnityEngine.Quaternion&)", (void*, Quat*))                 \
    X(void, body_velocity, "Rigidbody::get_linearVelocity_Injected(System.IntPtr,UnityEngine.Vector3&)", (void*, Vec3*))              \
    X(void, body_angular, "Rigidbody::get_angularVelocity_Injected(System.IntPtr,UnityEngine.Vector3&)", (void*, Vec3*))              \
    X(bool, body_kinematic, "Rigidbody::get_isKinematic_Injected(System.IntPtr)", (void*))                                            \
    X(void, put_body_position, "Rigidbody::set_position_Injected(System.IntPtr,UnityEngine.Vector3&)", (void*, const Vec3*))          \
    X(void, put_body_rotation, "Rigidbody::set_rotation_Injected(System.IntPtr,UnityEngine.Quaternion&)", (void*, const Quat*))       \
    X(void, move_body_position, "Rigidbody::MovePosition_Injected(System.IntPtr,UnityEngine.Vector3&)", (void*, const Vec3*))         \
    X(void, move_body_rotation, "Rigidbody::MoveRotation_Injected(System.IntPtr,UnityEngine.Quaternion&)", (void*, const Quat*))      \
    X(void, put_body_velocity, "Rigidbody::set_linearVelocity_Injected(System.IntPtr,UnityEngine.Vector3&)", (void*, const Vec3*))    \
    X(void, put_body_angular, "Rigidbody::set_angularVelocity_Injected(System.IntPtr,UnityEngine.Vector3&)", (void*, const Vec3*))    \
    X(void, put_body_kinematic, "Rigidbody::set_isKinematic_Injected(System.IntPtr,System.Boolean)", (void*, bool))                   \
    X(void, get_excluded, "Collider::get_excludeLayers_Injected(System.IntPtr,UnityEngine.LayerMask&)", (void*, i32*))                \
    X(void, put_excluded, "Collider::set_excludeLayers_Injected(System.IntPtr,UnityEngine.LayerMask&)", (void*, const i32*))          \
    X(float, get_time, "Time::get_time()", ())                                                                                        \
    X(float, get_delta, "Time::get_deltaTime()", ())                                                                                  \
    X(float, get_unscaled, "Time::get_unscaledTime()", ())                                                                            \
    X(float, get_unscaled_delta, "Time::get_unscaledDeltaTime()", ())                                                                 \
    X(float, get_fixed_delta, "Time::get_fixedDeltaTime()", ())                                                                       \
    X(double, get_realtime, "Time::get_realtimeSinceStartupAsDouble()", ())                                                           \
    X(i32, get_frame_count, "Time::get_frameCount()", ())

struct Entry {
    const char* name;
    void* code;
};
#define DECLARE(ret, id, symbol, args) Entry id##_entry = {"UnityEngine." symbol, nullptr};
ENGINE_FUNCTIONS(DECLARE)
#undef DECLARE

void* look_up(Entry& e) {
    if (!ready()) fail("%s: the game's runtime is not available", e.name);
    e.code = api.resolve_icall(e.name);
    if (e.code == nullptr) throw Error(Error::Kind::MissingSymbol, std::string("the engine has no function ") + e.name);
    return e.code;
}

template <class Fn>
Fn* code_of(Entry& e) {
    return reinterpret_cast<Fn*>(e.code ? e.code : look_up(e));
}
#define DEFINE(ret, id, symbol, args) \
    template <class... A>           \
    ret id(A... a) {                \
        return code_of<ret args>(id##_entry)(a...); \
    }
ENGINE_FUNCTIONS(DEFINE)
#undef DEFINE

[[noreturn]] void gone(const void* o, const char* what) {
    if (o == nullptr) throw Error(Error::Kind::NullObject, std::string("fast access on a null ") + what);
    throw Error(Error::Kind::DeadObject, std::string("fast access on a destroyed ") + what);
}

void* self(const game::Transform* t) {
    void* n = native(reinterpret_cast<const UnityBase*>(t));
    if (n == nullptr) [[unlikely]] gone(t, "Transform");
    return n;
}
void* self(const game::GameObject* o) {
    void* n = native(reinterpret_cast<const UnityBase*>(o));
    if (n == nullptr) [[unlikely]] gone(o, "GameObject");
    return n;
}
void* self(const game::Rigidbody* b) {
    void* n = native(reinterpret_cast<const UnityBase*>(b));
    if (n == nullptr) [[unlikely]] gone(b, "Rigidbody");
    return n;
}
void* self(const game::Collider* c) {
    void* n = native(reinterpret_cast<const UnityBase*>(c));
    if (n == nullptr) [[unlikely]] gone(c, "Collider");
    return n;
}
game::Transform* object_behind(GcHandle h) { return h ? reinterpret_cast<game::Transform*>(api.gchandle_get_target(h)) : nullptr; }

}  // namespace

std::string resolve_all() {
    std::string missing;
#define LOOK(ret, id, symbol, args)                                                                          \
    if (id##_entry.code == nullptr && (id##_entry.code = api.resolve_icall(id##_entry.name)) == nullptr) \
        missing += std::string(missing.empty() ? "" : "\n") + id##_entry.name;
    ENGINE_FUNCTIONS(LOOK)
#undef LOOK
    return missing;
}

Vec3 position(game::Transform* t) {
    Vec3 v;
    get_position(self(t), &v);
    return v;
}
Quat rotation(game::Transform* t) {
    Quat q;
    get_rotation(self(t), &q);
    return q;
}
Pose pose(game::Transform* t) {
    Pose p;
    get_pose(self(t), &p.p, &p.q);
    return p;
}
Vec3 local_position(game::Transform* t) {
    Vec3 v;
    get_local_position(self(t), &v);
    return v;
}
Quat local_rotation(game::Transform* t) {
    Quat q;
    get_local_rotation(self(t), &q);
    return q;
}
Pose local_pose(game::Transform* t) {
    Pose p;
    get_local_pose(self(t), &p.p, &p.q);
    return p;
}
Vec3 local_scale(game::Transform* t) {
    Vec3 v;
    get_local_scale(self(t), &v);
    return v;
}
Vec3 lossy_scale(game::Transform* t) {
    Vec3 v;
    get_lossy_scale(self(t), &v);
    return v;
}
void set_position(game::Transform* t, Vec3 p) { put_position(self(t), &p); }
void set_rotation(game::Transform* t, Quat q) { put_rotation(self(t), &q); }
void set_pose(game::Transform* t, const Pose& p) { put_pose(self(t), &p.p, &p.q); }
void set_local_position(game::Transform* t, Vec3 p) { put_local_position(self(t), &p); }
void set_local_rotation(game::Transform* t, Quat q) { put_local_rotation(self(t), &q); }
void set_local_pose(game::Transform* t, const Pose& p) { put_local_pose(self(t), &p.p, &p.q); }
void set_local_scale(game::Transform* t, Vec3 s) { put_local_scale(self(t), &s); }

int child_count(game::Transform* t) { return get_child_count(self(t)); }
game::Transform* child(game::Transform* t, int index) {
    void* n = self(t);
    const int count = get_child_count(n);
    if (unsigned(index) >= unsigned(count)) il2::detail::bad_index(index, count, "children");
    return object_behind(get_child(n, i32(index)));
}
game::Transform* parent(game::Transform* t) { return object_behind(get_parent(self(t))); }
void set_parent(game::Transform* t, game::Transform* p, bool world_position_stays) {
    put_parent(self(t), p ? self(p) : nullptr, world_position_stays);
}

bool active_self(game::GameObject* o) { return get_active_self(self(o)); }
bool active_in_hierarchy(game::GameObject* o) { return get_active_in_hierarchy(self(o)); }
void set_active(game::GameObject* o, bool active) { put_active(self(o), active); }

Pose pose(game::Rigidbody* b) {
    void* n = self(b);
    Pose p;
    body_position(n, &p.p);
    body_rotation(n, &p.q);
    return p;
}
Vec3 velocity(game::Rigidbody* b) {
    Vec3 v;
    body_velocity(self(b), &v);
    return v;
}
Vec3 angular_velocity(game::Rigidbody* b) {
    Vec3 v;
    body_angular(self(b), &v);
    return v;
}
bool kinematic(game::Rigidbody* b) { return body_kinematic(self(b)); }
void set_position(game::Rigidbody* b, Vec3 p) { put_body_position(self(b), &p); }
void set_rotation(game::Rigidbody* b, Quat q) { put_body_rotation(self(b), &q); }
void move_to(game::Rigidbody* b, const Pose& p) {
    void* n = self(b);
    move_body_position(n, &p.p);
    move_body_rotation(n, &p.q);
}
void set_velocity(game::Rigidbody* b, Vec3 v) { put_body_velocity(self(b), &v); }
void set_angular_velocity(game::Rigidbody* b, Vec3 v) { put_body_angular(self(b), &v); }
void set_kinematic(game::Rigidbody* b, bool on) { put_body_kinematic(self(b), on); }

i32 excluded_layers(game::Collider* c) {
    i32 layers = 0;
    get_excluded(self(c), &layers);
    return layers;
}
void set_excluded_layers(game::Collider* c, i32 layers) { put_excluded(self(c), &layers); }

float time() { return get_time(); }
float delta_time() { return get_delta(); }
float unscaled_time() { return get_unscaled(); }
float unscaled_delta_time() { return get_unscaled_delta(); }
float fixed_delta_time() { return get_fixed_delta(); }
double realtime() { return get_realtime(); }
int frame_count() { return get_frame_count(); }

}  // namespace il2::fast
