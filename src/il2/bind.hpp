// What the generated headers (src/gen) are made of: one slot per class, method and field, and the
// functions that go through them.
//
// A slot names a symbol of the game and remembers what it resolved to. Slots live in sections of
// their own, and the compiler and linker keep only those that code refers to, so walking a section
// lists exactly the symbols the built mod uses (symbols.hpp).
#pragma once

#include <cstring>

#include "il2/object.hpp"

#if defined(_MSC_VER) && !defined(__clang__)
#pragma section("il2c$m", read, write)
#pragma section("il2m$m", read, write)
#pragma section("il2f$m", read, write)
#pragma section("il2v$m", read, write)
#define IL2_IN_CLASSES __declspec(allocate("il2c$m"))
#define IL2_IN_METHODS __declspec(allocate("il2m$m"))
#define IL2_IN_FIELDS __declspec(allocate("il2f$m"))
#define IL2_IN_CONSTANTS __declspec(allocate("il2v$m"))
#else
#define IL2_IN_CLASSES __attribute__((section("il2_classes")))
#define IL2_IN_METHODS __attribute__((section("il2_methods")))
#define IL2_IN_FIELDS __attribute__((section("il2_fields")))
// No code refers to these, and still they must not be left out.
#define IL2_IN_CONSTANTS __attribute__((section("il2_constants"), used, retain))
#endif
#define IL2_CLASS IL2_IN_CLASSES inline static constinit ::il2::ClassSlot
#define IL2_METHOD IL2_IN_METHODS inline static constinit ::il2::MethodSlot
#define IL2_FIELD IL2_IN_FIELDS inline static constinit ::il2::FieldSlot
#define IL2_CONSTANTS IL2_IN_CONSTANTS inline static constinit ::il2::ConstantSlot
/// The slot of a class or enum of the game: IL2_CLASS_OF(game::Player) = class_slot(...).
#define IL2_CLASS_OF(...) template <> IL2_IN_CLASSES inline constinit const ::il2::ClassSlot class_slot_of<__VA_ARGS__>
/// The slot of a field, behind the class that only declares it: IL2_FIELD_OF(Pose::F::identity) = {...}.
#define IL2_FIELD_OF(...) IL2_IN_FIELDS inline constinit const ::il2::FieldSlot __VA_ARGS__

namespace il2 {

enum class State : u8 {
    Unresolved,
    Ok,
    Moved,    // field: found, but at another offset than in the dump; the real offset is used
    Missing,  // not there, or of another shape; using it throws
};

struct ClassSlot;

/// One field of a value type as the C++ struct has it; compared with the running game.
struct Member {
    const char* name;
    u32 offset;
    const char* type;
    const ClassSlot* value;  // the struct or enum it holds: compared as well
};

/// A class of the game.
struct ClassSlot {
    enum class Is : u8 { Named = 1, Closed, Array };

    Is is;
    mutable State state = State::Unresolved;
    u32 size;                           // value types: sizeof in C++, else 0
    const char* image;                  // Named: "Footlong.dll"
    const char* space;                  // Named: namespace
    const char* name;                   // Named: "Player"; nested types with the types around them: "Facility/Config"
    const ClassSlot* of;                // Closed: the generic type. Array: the element type
    const ClassSlot* const* arguments;  // Closed: ends with null
    const Member* members;              // value types: ends with a null name
    mutable Class* klass = nullptr;
};

constexpr ClassSlot class_slot(const char* image, const char* space, const char* name) {
    return {ClassSlot::Is::Named, State::Unresolved, 0, image, space, name, nullptr, nullptr, nullptr, nullptr};
}
constexpr ClassSlot closed_slot(const ClassSlot* generic, const ClassSlot* const* arguments) {
    return {ClassSlot::Is::Closed, State::Unresolved, 0, nullptr, nullptr, nullptr, generic, arguments, nullptr, nullptr};
}
constexpr ClassSlot array_slot(const ClassSlot* element) {
    return {ClassSlot::Is::Array, State::Unresolved, 0, nullptr, nullptr, nullptr, element, nullptr, nullptr, nullptr};
}
/// Turns one of the above into the slot of a value type.
constexpr ClassSlot value_slot(ClassSlot slot, u32 size, const Member* members) {
    slot.size = size;
    slot.members = members;
    return slot;
}

enum MethodFlags : u8 {
    kStatic = 1,
    kVirtual = 2,     // dispatched on the object
    kOnValue = 4,     // method of a value type: `this` is the address of the struct
};

struct MethodSlot {
    const ClassSlot* owner;
    const char* name;                  // ".ctor", "Die", "Footlong.IOnUpdate.get_Index"
    const char* params;                // full names, comma separated: "Footlong.Sosig,System.Single&"
    const char* returns;
    const ClassSlot* const* values;    // structs passed or returned by value; ends with null; may be null
    u8 flags;
    const ClassSlot* const* generics = nullptr;  // type arguments of a generic method; ends with null
    mutable State state = State::Unresolved;
    mutable const MethodInfo* method = nullptr;
    mutable Class* seen = nullptr;     // class of the last object that passed the type check
    mutable bool seen_unity = false;   // and whether that is a Unity object
    mutable bool direct_ready = false; // direct.hpp: its class has been initialised
};

struct FieldSlot {
    const ClassSlot* owner;
    const char* name;
    const char* type;
    i32 dumped;                        // offset in the dump; -1: not known (generic classes)
    bool is_static;
    const ClassSlot* value = nullptr;  // the struct or enum it holds, or an array of it: its layout must be right too
    mutable State state = State::Unresolved;
    mutable i32 offset = -1;           // from the running game; static: in the memory of the class
    mutable char* address = nullptr;   // static fields, from the first use on
};

/// An enumerator, or a constant of a class.
struct Constant {
    const char* name;
    u64 bits;                    // the value as it lies in memory
    const char* text = nullptr;  // that of a string
};

/// All of one enum or class. The compiler has put the values into the code that uses them, so nothing can be refused
/// in a game that has others: resolve_all() says it (symbols.hpp).
struct ConstantSlot {
    ClassSlot owner;         // its own: that the header is included does not mean that the mod uses the class
    const Constant* values;  // ends with a null name
};
/// The generated headers specialise this for every enum, and for classes that have constants.
template <class T>
struct ConstantsOf;

/// Whether a method's machine code can be redirected; found out by the generator from this build of
/// the game, used by hook.hpp to refuse at compile time.
enum class Hookable : u8 {
    Yes,
    TooShort,  // fewer than 20 bytes
    Shared,    // the same code serves several methods
    BadStart,  // the first instructions cannot be moved elsewhere
    Generic,   // code of a generic class or method, used for many types
    NoCode,    // abstract
};

// ---- slot of a C++ type

namespace detail {
template <class T>
constexpr ClassSlot undeclared() {
    static_assert(sizeof(T*) == 0, "include the generated header of this type (src/gen/INDEX.md lists them)");
    return {};
}
}  // namespace detail

/// gen/fwd.hpp defines this for every class and enum of the game, so a class can be named without its
/// header: `List<Sosig*>` needs only the name of Sosig.
template <class T>
inline constinit const ClassSlot class_slot_of = detail::undeclared<T>();

/// Where the slot of a type is: value types have it next to the table of their fields, T::Layout::slot;
/// hand-written classes as T::il2_class; everything else in class_slot_of<T>. Generic types specialise
/// this template.
template <class T>
struct ClassOf {
    static constexpr const ClassSlot* slot() {
        if constexpr (std::is_enum_v<T>) return &class_slot_of<T>;
        else if constexpr (requires { &T::Layout::slot; }) return &T::Layout::slot;
        else if constexpr (requires { &T::il2_class; }) return &T::il2_class;
        else return &class_slot_of<T>;
    }
};
template <class T>
struct ClassOf<T*> : ClassOf<T> {};
template <class T>
struct ClassOf<Ref<T>> : ClassOf<T> {};
template <class T>
struct ClassOf<const T> : ClassOf<T> {};

/// The slot of a type: `slot_of<game::Player>()` (or `<game::Player*>`), `slot_of<float>()`.
template <class T>
constexpr const ClassSlot* slot_of() {
    return ClassOf<std::remove_cvref_t<T>>::slot();
}

/// Null-terminated list of slots.
template <class... T>
inline constexpr const ClassSlot* slots[] = {slot_of<T>()..., nullptr};

#define IL2_NAME_CLASS(Cpp, Image, Space, Name, Size)                                     \
    template <>                                                                           \
    struct ClassOf<Cpp> {                                                                 \
        IL2_CLASS value = value_slot(class_slot(Image, Space, Name), Size, nullptr);      \
        static constexpr const ClassSlot* slot() { return &value; }                       \
    }
IL2_NAME_CLASS(Object, "mscorlib.dll", "System", "Object", 0);
IL2_NAME_CLASS(String, "mscorlib.dll", "System", "String", 0);
IL2_NAME_CLASS(bool, "mscorlib.dll", "System", "Boolean", 1);
IL2_NAME_CLASS(char16_t, "mscorlib.dll", "System", "Char", 2);
IL2_NAME_CLASS(i8, "mscorlib.dll", "System", "SByte", 1);
IL2_NAME_CLASS(u8, "mscorlib.dll", "System", "Byte", 1);
IL2_NAME_CLASS(i16, "mscorlib.dll", "System", "Int16", 2);
IL2_NAME_CLASS(u16, "mscorlib.dll", "System", "UInt16", 2);
IL2_NAME_CLASS(i32, "mscorlib.dll", "System", "Int32", 4);
IL2_NAME_CLASS(u32, "mscorlib.dll", "System", "UInt32", 4);
IL2_NAME_CLASS(i64, "mscorlib.dll", "System", "Int64", 8);
IL2_NAME_CLASS(u64, "mscorlib.dll", "System", "UInt64", 8);
IL2_NAME_CLASS(float, "mscorlib.dll", "System", "Single", 4);
IL2_NAME_CLASS(double, "mscorlib.dll", "System", "Double", 8);
IL2_NAME_CLASS(void*, "mscorlib.dll", "System", "IntPtr", 8);
IL2_NAME_CLASS(Vec2, "UnityEngine.CoreModule.dll", "UnityEngine", "Vector2", 8);
IL2_NAME_CLASS(Vec3, "UnityEngine.CoreModule.dll", "UnityEngine", "Vector3", 12);
IL2_NAME_CLASS(Vec4, "UnityEngine.CoreModule.dll", "UnityEngine", "Vector4", 16);
IL2_NAME_CLASS(Quat, "UnityEngine.CoreModule.dll", "UnityEngine", "Quaternion", 16);
IL2_NAME_CLASS(Color, "UnityEngine.CoreModule.dll", "UnityEngine", "Color", 16);
#undef IL2_NAME_CLASS

template <class T>
struct ClassOf<Array<T>> {
    IL2_CLASS value = array_slot(slot_of<T>());
    static constexpr const ClassSlot* slot() { return &value; }
};

namespace detail {
struct Generic {  // generic value types of the C# library that object.hpp defines
    IL2_CLASS nullable = class_slot("mscorlib.dll", "System", "Nullable`1");
    IL2_CLASS key_value = class_slot("mscorlib.dll", "System.Collections.Generic", "KeyValuePair`2");
    template <int N>
    struct Tuple {
        static constexpr char name[] = {'V', 'a', 'l', 'u', 'e', 'T', 'u', 'p', 'l', 'e', '`', char('0' + N), 0};
        IL2_CLASS value = class_slot("mscorlib.dll", "System", name);
    };
};
}  // namespace detail

template <class T>
struct ClassOf<Nullable<T>> {
    static constexpr Member members[] = {{"hasValue", 0, "System.Boolean", nullptr}, {"value", offsetof(Nullable<T>, value), "T", nullptr}, {}};
    IL2_CLASS value = value_slot(closed_slot(&detail::Generic::nullable, slots<T>), sizeof(Nullable<T>), members);
    static constexpr const ClassSlot* slot() { return &value; }
};
template <class K, class V>
struct ClassOf<KeyValuePair<K, V>> {
    using Pair = KeyValuePair<K, V>;
    static constexpr Member members[] = {{"key", offsetof(Pair, key), "TKey", nullptr}, {"value", offsetof(Pair, value), "TValue", nullptr}, {}};
    IL2_CLASS value = value_slot(closed_slot(&detail::Generic::key_value, slots<K, V>), sizeof(Pair), members);
    static constexpr const ClassSlot* slot() { return &value; }
};
template <class... T>
struct ClassOf<ValueTuple<T...>> {
    IL2_CLASS value = value_slot(closed_slot(&detail::Generic::Tuple<int(sizeof...(T))>::value, slots<T...>), sizeof(ValueTuple<T...>), nullptr);
    static constexpr const ClassSlot* slot() { return &value; }
};

// ---- using a slot. Each of these resolves the slot when that has not happened yet, and throws an
// Error that names the symbol when something is wrong.

/// The class; its static constructor has not necessarily run.
Class* resolve(const ClassSlot& slot);
const MethodInfo* resolve(const MethodSlot& slot);
void resolve(const FieldSlot& slot);

template <class T>
Class* class_of() {
    const ClassSlot* slot = slot_of<T>();
    return slot->klass ? slot->klass : resolve(*slot);
}

/// Calls the method. `args` holds pointers to values, and for references the object pointer itself.
/// Returns the object, or the boxed value; null for void.
Object* invoke(const MethodSlot& slot, const void* self, void* const* args);
/// The same, without dispatch on the object: `base.Method()`.
Object* invoke_exact(const MethodSlot& slot, const void* self, void* const* args);

namespace detail {
template <class T>
struct NullableArgument {
    using type = void;
};
template <class T>
struct NullableArgument<Nullable<T>> {
    using type = T;
};
/// Attributes of fields and methods, as the runtime has them.
constexpr int kStaticMember = 0x10, kLiteral = 0x40;
/// A field of the class itself; null when there is none.
FieldInfo* field_named(Class* klass, const char* name);
/// "System.Collections.Generic.List<Footlong.Sosig>", as the runtime writes types and the slots have them.
std::string type_name(const Type* type);
/// Is this one of a list of types ("System.Byte*,System.Int32") a raw pointer? In C++ it is a `void*` like an IntPtr,
/// but the runtime takes and returns it as it is, and an IntPtr like other values: by address and in a box.
bool is_raw_pointer(const char* types, int index);
/// The value in the box that a method has returned.
const void* content(const MethodSlot& slot, const Object* box);
/// Throws an exception of the game as an Error, with everything the game says about it.
[[noreturn]] void throw_managed(const MethodSlot& slot, Exception* exception);
}  // namespace detail

/// What invoke() has returned as a C++ type: a pointer, a value or a Nullable.
template <class R>
R result_as(const MethodSlot& slot, Object* result) {
    using Inner = typename detail::NullableArgument<R>::type;
    if constexpr (std::is_pointer_v<R> && std::is_class_v<std::remove_pointer_t<R>>) {
        return reinterpret_cast<R>(result);
    } else if constexpr (!std::is_void_v<Inner>) {
        // An empty one comes back as null, a full one as a box of the plain value.
        if (COOP_MUT("empty_is_zero") && result == nullptr) return R(Inner{});
        return result ? R(*static_cast<const Inner*>(detail::content(slot, result))) : R();
    } else {
        if constexpr (std::is_pointer_v<R>)
            if (detail::is_raw_pointer(slot.returns, 0)) return reinterpret_cast<R>(result);
        R value;
        std::memcpy(static_cast<void*>(&value), detail::content(slot, result), sizeof value);
        return value;
    }
}
template <class R>
R invoke_as(const MethodSlot& slot, const void* self, void* const* args) {
    return result_as<R>(slot, invoke(slot, self, args));
}

/// A new object of the class, before its constructor runs. For value types: use the struct itself.
Object* allocate(const ClassSlot& slot);

/// Address of an instance field.
char* field_slow(const FieldSlot& slot, const void* self);
inline char* field(const FieldSlot& slot, const void* self) {
    if (detail::is_null(self) || slot.offset < 0) [[unlikely]] return field_slow(slot, self);
    return const_cast<char*>(static_cast<const char*>(self)) + slot.offset;
}
/// Address of a static field; runs the static constructor of the class first.
char* static_field_slow(const FieldSlot& slot);
inline char* static_field(const FieldSlot& slot) { return slot.address ? slot.address : static_field_slow(slot); }

/// "Footlong.Facility+Config", "Footlong.Player.Die(DamageSummary)", "Footlong.Player._maxHealth".
std::string describe(const ClassSlot& slot);
std::string describe(const MethodSlot& slot);
std::string describe(const FieldSlot& slot);

}  // namespace il2
