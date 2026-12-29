// The exported C functions of libil2cpp.so that this layer uses, and the few runtime structures it
// reads directly. Everything else in the mod goes through the typed layer above.
#pragma once

#include <string>

#include "base/types.hpp"

namespace il2 {

using namespace coop;  // u8, i32, Vec3, ...

struct Object;
struct String;
struct Exception;

// Opaque runtime types.
struct Assembly;
struct Class;
struct Domain;
struct FieldInfo;
struct Image;
struct Thread;
struct Type;

/// A GC handle is a pointer in this runtime, not a 32-bit number.
using GcHandle = void*;

/// The first fields of the runtime's MethodInfo. There is no exported function that gives the code
/// address, so this part of the layout is relied on (and compared with the exported getters by
/// init()).
struct MethodInfo {
    void* code;          // machine code; called with the method's C signature
    void* virtual_code;  // the same for boxed value types
    void (*invoker)(void* code, const MethodInfo* method, void* self, void** args, void* result);
    const char* name;
    Class* owner;
    const Type* returns;
    const Type* const* params;
    void* generics[2];
    u32 token;
    u16 flags;
    u16 impl_flags;
    u16 slot;
    u8 param_count;
    u8 bits;

    /// A generic method without its type arguments: a pattern, not to be called.
    bool open_generic() const { return bits & 1; }
    /// The code takes generic values by pointer because no version for this instance was compiled.
    bool fully_shared() const { return bits & 8; }
};
static_assert(sizeof(void*) == 8 && offsetof(MethodInfo, flags) == 0x4C && offsetof(MethodInfo, bits) == 0x53);

// clang-format off
#define IL2_EXPORTS(X)                                                                           \
    X(Domain*, domain_get, ())                                                                   \
    X(const Assembly*, domain_assembly_open, (Domain*, const char* name))                        \
    X(const Image*, assembly_get_image, (const Assembly*))                                       \
    X(const Image*, get_corlib, ())                                                              \
    X(Class*, class_from_name, (const Image*, const char* name_space, const char* name))         \
    X(Class*, class_from_il2cpp_type, (const Type*))                                             \
    X(Class*, class_from_system_type, (Object* system_type))                                     \
    X(const Type*, class_get_type, (Class*))                                                     \
    X(const char*, class_get_name, (Class*))                                                     \
    X(const char*, class_get_namespace, (Class*))                                                \
    X(Class*, class_get_parent, (Class*))                                                        \
    X(Class*, class_get_declaring_type, (Class*))                                                \
    X(Class*, class_get_element_class, (Class*))                                                 \
    X(Class*, class_get_nested_types, (Class*, void** iter))                                     \
    X(const MethodInfo*, class_get_methods, (Class*, void** iter))                               \
    X(FieldInfo*, class_get_fields, (Class*, void** iter))                                       \
    X(Class*, array_class_get, (Class* element, u32 rank))                                       \
    X(bool, class_is_assignable_from, (Class* target, Class* from))                              \
    X(bool, class_is_valuetype, (const Class*))                                                  \
    X(i32, class_value_size, (Class*, u32* align))                                               \
    X(void*, class_get_static_field_data, (const Class*))                                        \
    X(void, runtime_class_init, (Class*))                                                        \
    X(const char*, field_get_name, (FieldInfo*))                                                 \
    X(const Type*, field_get_type, (FieldInfo*))                                                 \
    X(size_t, field_get_offset, (FieldInfo*))                                                     \
    X(int, field_get_flags, (FieldInfo*))                                                        \
    X(void, field_static_get_value, (FieldInfo*, void* value))                                   \
    X(const char*, method_get_name, (const MethodInfo*))                                         \
    X(Class*, method_get_class, (const MethodInfo*))                                             \
    X(u32, method_get_flags, (const MethodInfo*, u32* impl_flags))                               \
    X(u32, method_get_param_count, (const MethodInfo*))                                          \
    X(const Type*, method_get_param, (const MethodInfo*, u32 index))                             \
    X(const Type*, method_get_return_type, (const MethodInfo*))                                  \
    X(Object*, method_get_object, (const MethodInfo*, Class*))                                   \
    X(const MethodInfo*, method_get_from_reflection, (Object* reflection_method))                \
    X(char*, type_get_name, (const Type*))                                                       \
    X(Object*, type_get_object, (const Type*))                                                   \
    X(void, free, (void*))                                                                       \
    X(Object*, object_new, (Class*))                                                             \
    X(const MethodInfo*, object_get_virtual_method, (Object*, const MethodInfo*))                \
    X(Object*, value_box, (Class*, void* data))                                                  \
    X(void*, array_new, (Class* element, uintptr_t length))                                      \
    X(Object*, runtime_invoke, (const MethodInfo*, void* self, void** args, Exception** error))  \
    X(void, format_exception, (const Exception*, char* text, int size))                          \
    X(String*, string_new_utf16, (const char16_t*, i32 length))                                  \
    X(i32, string_length, (String*))                                                             \
    X(char16_t*, string_chars, (String*))                                                        \
    X(GcHandle, gchandle_new, (Object*, bool pinned))                                            \
    X(GcHandle, gchandle_new_weakref, (Object*, bool track_resurrection))                        \
    X(Object*, gchandle_get_target, (GcHandle))                                                  \
    X(void, gchandle_free, (GcHandle))                                                           \
    X(void, gc_wbarrier_set_field, (Object* owner, void** field, void* value))                   \
    X(void*, resolve_icall, (const char* name))                                                  \
    X(Thread*, thread_current, ())
// clang-format on

/// Every function carries the name of its export without the `il2cpp_` prefix.
struct Api {
#define IL2_DECLARE(ret, name, args) ret(*name) args = nullptr;
    IL2_EXPORTS(IL2_DECLARE)
#undef IL2_DECLARE
};

extern Api api;

/// Fills the table. `symbol` returns the address of an export or null. Returns the names of the
/// missing exports, separated by spaces; empty when complete.
std::string fill_api(Api& table, void* (*symbol)(void* library, const char* name), void* library);

}  // namespace il2
