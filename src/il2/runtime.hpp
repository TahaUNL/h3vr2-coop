// Start and end of the layer, and what the whole mod shares: handles, casts, type objects, boxing.
#pragma once

#include "il2/bind.hpp"

namespace il2 {

/// Finds libil2cpp.so in this process, fills the API table and checks that the runtime looks the way
/// this layer expects. Call on the game's main thread; throws Error.
void init();
/// The same with a ready table (tests).
void init(const Api& table);
/// From here on nothing managed is called or freed any more: calls throw, handles are left alone.
/// For the unload callback, which comes on another thread while the game is shutting down.
void detach();
/// init() succeeded and detach() has not been called.
bool ready();
/// Which build of the game is running: the build id of its libil2cpp.so in hexadecimal.
/// gen/build.hpp has the one that the headers were made from (game::kBuildId).
std::string build_id();

/// "Footlong.Sosig": the class of an object, for messages. "null" for null.
std::string class_name(const Object* o);

// ---- casts. C# rules: null stays null, interfaces count.

namespace detail {
bool is_a(const Object* o, Class* klass);
[[noreturn]] void bad_cast(const Object* o, const ClassSlot& wanted);
}  // namespace detail

template <class T>
bool is(const Object* o) {
    return o != nullptr && detail::is_a(o, class_of<T>());
}
/// The object as a T, or null when it is something else.
template <class T>
T* try_cast(Object* o) {
    return is<T>(o) ? reinterpret_cast<T*>(o) : nullptr;
}
/// The object as a T; throws BadCast when it is something else.
template <class T>
T* cast(Object* o) {
    if (o != nullptr && !detail::is_a(o, class_of<T>())) detail::bad_cast(o, *slot_of<T>());
    return reinterpret_cast<T*>(o);
}

/// System.Type.
struct SystemType : Object {
    IL2_CLASS il2_class = class_slot("mscorlib.dll", "System", "Type");
};
/// typeof(T).
SystemType* type_object(const ClassSlot& slot);
template <class T>
SystemType* type_object() {
    return type_object(*slot_of<T>());
}

// ---- boxes

template <class T>
Object* box(const T& value) {
    return api.value_box(class_of<T>(), const_cast<void*>(static_cast<const void*>(&value)));
}
/// The value in a box; throws when the box holds another type.
template <class T>
T& unbox(Object* o) {
    if (o == nullptr) detail::null_access("box");
    if (o->klass != class_of<T>()) detail::bad_cast(o, *slot_of<T>());
    return *reinterpret_cast<T*>(o + 1);
}

// ---- new objects

template <class T>
Array<T>* new_array(int length) {
    if (length < 0) detail::bad_index(length, 0, "new array");
    return static_cast<Array<T>*>(api.array_new(class_of<T>(), uintptr_t(length)));
}
/// `new T(args...)`; the same as T::New(args...).
template <class T, class... A>
T* new_object(A&&... args) {
    return T::New(static_cast<A&&>(args)...);
}

// ---- keeping objects

/// Keeps an object alive for as long as the handle exists. For members, statics, containers and
/// captured variables: memory of ours that the garbage collector does not see.
/// A Unity object can still be destroyed by the game; `live()` tells.
template <class T>
class Handle {
public:
    Handle() = default;
    Handle(T* o) : object_(o), handle_(o ? api.gchandle_new(reinterpret_cast<Object*>(o), false) : nullptr) {}
    Handle(Handle&& other) noexcept : object_(other.object_), handle_(other.handle_) {
        other.object_ = nullptr;
        other.handle_ = nullptr;
    }
    Handle& operator=(Handle&& other) noexcept {
        if (this != &other) {
            reset();
            object_ = other.object_;
            handle_ = other.handle_;
            other.object_ = nullptr;
            other.handle_ = nullptr;
        }
        return *this;
    }
    Handle& operator=(T* o) { return *this = Handle(o); }
    ~Handle() { reset(); }

    T* get() const { return object_; }
    operator T*() const { return object_; }
    T* operator->() const { return object_; }
    /// The object, or null when it is gone (destroyed Unity object).
    T* live() const;
    void reset() {
        if (handle_ != nullptr && (ready() || COOP_MUT("freed_after_detach")) && !COOP_MUT("handle_never_freed")) api.gchandle_free(handle_);
        object_ = nullptr;
        handle_ = nullptr;
    }

private:
    T* object_ = nullptr;
    GcHandle handle_ = nullptr;
};

/// Remembers an object without keeping it alive.
template <class T>
class WeakHandle {
public:
    WeakHandle() = default;
    explicit WeakHandle(T* o) : handle_(o ? api.gchandle_new_weakref(reinterpret_cast<Object*>(o), false) : nullptr) {}
    WeakHandle(WeakHandle&& other) noexcept : handle_(other.handle_) { other.handle_ = nullptr; }
    WeakHandle& operator=(WeakHandle&& other) noexcept {
        if (this != &other) {
            reset();
            handle_ = other.handle_;
            other.handle_ = nullptr;
        }
        return *this;
    }
    ~WeakHandle() { reset(); }

    /// The object, or null when the collector has taken it.
    T* get() const { return handle_ && ready() ? reinterpret_cast<T*>(api.gchandle_get_target(handle_)) : nullptr; }
    void reset() {
        if (handle_ != nullptr && ready()) api.gchandle_free(handle_);
        handle_ = nullptr;
    }

private:
    GcHandle handle_ = nullptr;
};

// ---- Unity objects

/// Base of every class that derives from UnityEngine.Object.
struct UnityBase : Object {};

/// Not null and not destroyed. For an object of another kind (through an interface pointer, say):
/// not null.
bool alive(const UnityBase* o);
bool alive(const Object* o);
/// The engine's object behind a Unity object; null when destroyed.
void* native(const UnityBase* o);

template <class T>
T* Handle<T>::live() const {
    return alive(object_) ? object_ : nullptr;
}

}  // namespace il2
