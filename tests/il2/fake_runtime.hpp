// A made-up IL2CPP runtime for the host tests: classes, methods and objects are described in C++, the
// exported API works on these descriptions. Methods are ordinary C++ functions with the C signature a
// compiled game method has, so calls through the invoker, direct calls and hooks all reach the same
// code.
#pragma once

#include <cstring>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <type_traits>
#include <vector>

#include "il2/il2.hpp"

namespace fake {

using il2::MethodInfo;
using il2::Object;

struct FakeClass;

struct FakeType {
    FakeClass* klass = nullptr;
    bool byref = false;
};

struct FakeField {
    std::string name;
    FakeType type;
    int offset;
    bool is_static;
    FakeClass* owner;
    bool is_constant = false;
    coop::u64 bits = 0;               // of a constant
    const char* text = nullptr;       // of a constant string
};

struct FakeMethod : MethodInfo {
    std::string name_text;
    std::vector<const il2::Type*> param_types;
    FakeMethod* overrides = nullptr;
};

struct FakeClass {
    std::string image, space, name;
    std::string shown;  // type name when it is not space.name (generics, arrays)
    FakeClass* parent = nullptr;
    FakeClass* outer = nullptr;
    std::vector<FakeClass*> interfaces, nested;
    bool is_value = false, is_interface = false;
    int size = 16;  // instance size with header
    FakeType type, ref_type;
    std::vector<std::unique_ptr<FakeField>> fields;
    std::vector<std::unique_ptr<FakeMethod>> methods;
    FakeClass* element = nullptr;  // arrays
    char statics[64] = {};
    int inits = 0;
    Object* type_object = nullptr;
};

struct FakeException {
    il2::Class* klass;
    void* monitor;
    std::string text;
};

/// Everything the tests want to look at.
struct World {
    std::vector<std::unique_ptr<FakeClass>> classes;
    std::map<void*, Object*> handles;  // handle → object (weak ones: null after collect())
    std::set<void*> weak;
    int barriers = 0, strings = 0, objects = 0;
    std::string thrown;  // text of the last exception
};
World& world();

/// Installs the API table and the few classes every test needs. Forgets everything from before.
void start();

FakeClass* add_class(const char* image, const char* space, const char* name, FakeClass* parent = nullptr);
FakeClass* add_value(const char* image, const char* space, const char* name, int size);
FakeClass* add_nested(FakeClass* outer, const char* name, FakeClass* parent = nullptr);
/// A closed generic class that MakeGenericType will find. Shown as "List<Footlong.Sosig>".
FakeClass* add_closed(FakeClass* generic, std::vector<FakeClass*> arguments);
FakeClass* find(const char* full_name);
FakeClass* array_of(FakeClass* element);
FakeField* add_field(FakeClass* k, const char* name, FakeClass* type, int offset, bool is_static = false);
/// A constant of a class; for an enumerator `type` is the enum itself.
FakeField* add_constant(FakeClass* k, const char* name, FakeClass* type, coop::u64 bits, const char* text = nullptr);

const il2::Type* type_of(FakeClass* k, bool byref = false);
FakeMethod* add_method_raw(FakeClass* k, const char* name, const il2::Type* returns, std::vector<const il2::Type*> params, void* code,
                           void (*invoker)(void*, const MethodInfo*, void*, void**, void*), int flags);
/// Throws a managed exception out of a fake game method. `text` is type and message; the stack comes from its ToString.
[[noreturn]] void throw_managed(const std::string& text, const char* klass = "System.Exception");

Object* new_object(FakeClass* k);
/// A Unity object with a living engine side; `kill` ends that side.
Object* new_unity(FakeClass* k);
void kill(Object* o);
/// Weak handles to this object now read null.
void collect(Object* o);
/// Delegate.DynamicInvoke: calls the delegate's method on its target through reflection.
void dynamic_invoke(Object* delegate, std::vector<void*> args);

// ---- from a C++ function to a method

template <class T>
struct Unpack {  // values: args[i] is an address
    static T get(void* p) { return *static_cast<T*>(p); }
};
template <class T>
    requires std::is_class_v<T>
struct Unpack<T*> {
    static T* get(void* p) { return static_cast<T*>(p); }
};
template <>
struct Unpack<char*> {  // `byte*` of C#: comes as it is; an IntPtr is a `void*` here and a value
    static char* get(void* p) { return static_cast<char*>(p); }
};
template <class T>
struct Unpack<T&> {
    static T& get(void* p) { return *static_cast<T*>(p); }
};

template <class F>
struct Invoker;
template <class R, class... A>
struct Invoker<R (*)(A..., const MethodInfo*)>;  // not deducible, see below

template <class Signature, bool kStaticMethod>
struct InvokerOf;
template <class R, class... A>
struct InvokerOf<R(A...), true> {
    using Fn = R (*)(A..., const MethodInfo*);
    template <size_t... I>
    static void call(void* code, const MethodInfo* m, void** args, void* result, std::index_sequence<I...>) {
        if constexpr (std::is_void_v<R>) reinterpret_cast<Fn>(code)(Unpack<A>::get(args[I])..., m);
        else if constexpr (std::is_reference_v<R>) *static_cast<void**>(result) = &reinterpret_cast<Fn>(code)(Unpack<A>::get(args[I])..., m);
        else *static_cast<R*>(result) = reinterpret_cast<Fn>(code)(Unpack<A>::get(args[I])..., m);
    }
    static void run(void* code, const MethodInfo* m, void*, void** args, void* result) { call(code, m, args, result, std::index_sequence_for<A...>()); }
};
template <class R, class S, class... A>
struct InvokerOf<R(S, A...), false> {
    using Fn = R (*)(S, A..., const MethodInfo*);
    template <size_t... I>
    static void call(void* code, const MethodInfo* m, void* self, void** args, void* result, std::index_sequence<I...>) {
        S s = static_cast<S>(self);
        if constexpr (std::is_void_v<R>) reinterpret_cast<Fn>(code)(s, Unpack<A>::get(args[I])..., m);
        else *static_cast<R*>(result) = reinterpret_cast<Fn>(code)(s, Unpack<A>::get(args[I])..., m);
    }
    static void run(void* code, const MethodInfo* m, void* self, void** args, void* result) {
        call(code, m, self, args, result, std::index_sequence_for<A...>());
    }
};

/// `add_method<void(Player*, float)>(k, "Heal", &heal, "System.Void", {"System.Single"})`; the function
/// takes a `const MethodInfo*` at the end like all compiled methods.
std::vector<const il2::Type*> types_of(const std::vector<const char*>& names);  // "Game.Sosig&"
template <class Signature>
FakeMethod* add_method(FakeClass* k, const char* name, typename InvokerOf<Signature, false>::Fn fn, const char* returns, std::vector<const char*> params,
                       int flags = 0) {
    return add_method_raw(k, name, type_of(find(returns)), types_of(params), reinterpret_cast<void*>(fn), &InvokerOf<Signature, false>::run, flags);
}
template <class Signature>
FakeMethod* add_static(FakeClass* k, const char* name, typename InvokerOf<Signature, true>::Fn fn, const char* returns, std::vector<const char*> params) {
    return add_method_raw(k, name, type_of(find(returns)), types_of(params), reinterpret_cast<void*>(fn), &InvokerOf<Signature, true>::run, 0x10);
}

}  // namespace fake
