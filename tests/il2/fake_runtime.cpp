#include "fake_runtime.hpp"

#include <cstdio>
#include <cstdlib>

namespace fake {

namespace {

World g_world;
std::map<std::string, std::string> g_images;

struct Managed {
    FakeException* exception;
};

FakeClass* klass(const il2::Class* k) { return reinterpret_cast<FakeClass*>(const_cast<il2::Class*>(k)); }
il2::Class* raw(FakeClass* k) { return reinterpret_cast<il2::Class*>(k); }
const FakeType& fake_type(const il2::Type* t) { return *reinterpret_cast<const FakeType*>(t); }
FakeField* field(il2::FieldInfo* f) { return reinterpret_cast<FakeField*>(f); }
const FakeMethod* method(const MethodInfo* m) { return static_cast<const FakeMethod*>(m); }

std::string full_name(const FakeClass* k) {
    if (!k->shown.empty()) return k->shown;
    if (k->outer) return full_name(k->outer) + "." + k->name;  // the runtime separates nested types with a dot
    return k->space.empty() ? k->name : k->space + "." + k->name;
}

/// "System.Nullable<System.Int32>", as the runtime prints closed generic types.
std::string closed_name(const FakeClass* generic, const std::vector<FakeClass*>& arguments) {
    std::string name = full_name(generic);
    name.resize(std::min(name.size(), name.find('`')));
    for (size_t i = 0; i < arguments.size(); i++) name += (i ? "," : "<") + full_name(arguments[i]);
    return name + ">";
}

template <class T>
T* next(const std::vector<T*>& list, void** iter) {
    auto i = reinterpret_cast<size_t>(*iter);
    *iter = reinterpret_cast<void*>(i + 1);
    return i < list.size() ? list[i] : nullptr;
}
template <class T>
T* next(const std::vector<std::unique_ptr<T>>& list, void** iter) {
    auto i = reinterpret_cast<size_t>(*iter);
    *iter = reinterpret_cast<void*>(i + 1);
    return i < list.size() ? list[i].get() : nullptr;
}

bool assignable(FakeClass* target, FakeClass* from) {
    for (FakeClass* k = from; k; k = k->parent) {
        if (k == target) return true;
        for (FakeClass* i : k->interfaces)
            if (assignable(target, i)) return true;
    }
    return false;
}

Object* box(FakeClass* k, const void* data) {
    if (k->name == "Nullable`1") {
        if (!*static_cast<const bool*>(data)) return nullptr;
        FakeClass* inner = k->element;
        return box(inner, static_cast<const char*>(data) + (k->size - inner->size));
    }
    Object* o = new_object(k);
    std::memcpy(static_cast<void*>(o + 1), data, size_t(k->size - 16));
    return o;
}

Object* invoke(const MethodInfo* m, void* self, void** args, il2::Exception** error) {
    *error = nullptr;
    FakeClass* returns = fake_type(m->returns).klass;
    alignas(16) char result[512] = {};
    try {
        m->invoker(m->code, m, self, args, result);
    } catch (const Managed& e) {
        *error = reinterpret_cast<il2::Exception*>(e.exception);
        return nullptr;
    }
    if (returns->name == "Void") return nullptr;
    if (returns->is_value) return box(returns, result);
    return *reinterpret_cast<Object**>(result);
}

il2::Object* type_object(const il2::Type* t) {
    FakeClass* k = fake_type(t).klass;
    if (!k->type_object) {
        k->type_object = new_object(find("System.Type"));
        *reinterpret_cast<FakeClass**>(k->type_object + 1) = k;
    }
    return k->type_object;
}

Object* make_generic(Object* definition, il2::Array<Object*>* arguments, const MethodInfo*) {
    std::vector<FakeClass*> types;
    for (Object* t : *arguments) types.push_back(*reinterpret_cast<FakeClass**>(t + 1));
    FakeClass* closed = find(closed_name(*reinterpret_cast<FakeClass**>(definition + 1), types).c_str());
    return closed ? type_object(&reinterpret_cast<const il2::Type&>(closed->type)) : nullptr;
}

/// Exception.ToString. The last part of every line of a stack is always the same in a finished game.
il2::String* exception_to_string(Object* self, const MethodInfo*) {
    return il2::new_string(reinterpret_cast<FakeException*>(self)->text + "\n  at Fake.Method (System.Int32 x) [0x00000] in <00000000000000000000000000000000>:0 " +
                           "\n  at Fake.Caller () [0x00000] in <00000000000000000000000000000000>:0 ");
}
il2::String* no_string(Object*, const MethodInfo*) { throw_managed("System.Exception: not even this works"); }

// ---- mscorlib's delegates, as far as the layer relies on them

struct FakeDelegate : Object {
    void *method_ptr, *invoke_impl, *target;
    const MethodInfo* method;
    void *trampoline, *extra_arg, *method_code;
};
void delegate_ctor(FakeDelegate* self, Object* target, void* method_ptr, const MethodInfo*) {
    if (target == nullptr) throw_managed("Delegate to an instance method cannot have null 'this'.");
    self->method = static_cast<const MethodInfo*>(method_ptr);
    self->target = target;
    self->method_ptr = self->invoke_impl = self->method->code;
    self->method_code = target;
    self->extra_arg = self;
}

void to_string_dummy() {}

template <class F>
void set(F*& slot, F* fn) {
    slot = fn;
}

}  // namespace

World& world() { return g_world; }

FakeClass* find(const char* name) {
    for (const auto& k : g_world.classes)
        if (full_name(k.get()) == name) return k.get();
    const std::string n = name;
    if (n.size() > 2 && n.ends_with("[]")) return array_of(find(n.substr(0, n.size() - 2).c_str()));
    std::printf("fake runtime: no class %s\n", name);
    std::fflush(stdout);
    std::abort();
}

static FakeClass* add(const char* image, const char* space, const char* name, FakeClass* parent) {
    auto k = std::make_unique<FakeClass>();
    k->image = image;
    k->space = space;
    k->name = name;
    k->parent = parent;
    if (parent) k->size = parent->size;
    k->type = {k.get(), false};
    k->ref_type = {k.get(), true};
    g_images[image] = image;
    g_world.classes.push_back(std::move(k));
    return g_world.classes.back().get();
}

FakeClass* add_class(const char* image, const char* space, const char* name, FakeClass* parent) {
    return add(image, space, name, parent ? parent : g_world.classes.empty() ? nullptr : g_world.classes.front().get());
}
FakeClass* add_value(const char* image, const char* space, const char* name, int size) {
    FakeClass* k = add_class(image, space, name);
    k->is_value = true;
    k->size = 16 + size;
    return k;
}
FakeClass* add_nested(FakeClass* outer, const char* name, FakeClass* parent) {
    FakeClass* k = add_class(outer->image.c_str(), "", name, parent);
    k->outer = outer;
    outer->nested.push_back(k);
    return k;
}
FakeClass* add_closed(FakeClass* generic, std::vector<FakeClass*> arguments) {
    FakeClass* k = add_class(generic->image.c_str(), generic->space.c_str(), generic->name.c_str(), generic->parent);
    k->shown = closed_name(generic, arguments);
    k->is_value = generic->is_value;
    k->outer = generic->outer;
    k->element = arguments[0];
    return k;
}
FakeClass* array_of(FakeClass* element) {
    const std::string name = full_name(element) + "[]";
    for (const auto& k : g_world.classes)
        if (k->shown == name) return k.get();
    FakeClass* k = add_class("mscorlib.dll", "", "array", nullptr);
    k->shown = name;
    k->element = element;
    return k;
}
FakeField* add_field(FakeClass* k, const char* name, FakeClass* type, int offset, bool is_static) {
    k->fields.push_back(std::make_unique<FakeField>(FakeField{name, {type, false}, offset, is_static, k}));
    if (!is_static) k->size = std::max(k->size, offset + 8);
    return k->fields.back().get();
}
FakeField* add_constant(FakeClass* k, const char* name, FakeClass* type, coop::u64 bits, const char* text) {
    FakeField* f = add_field(k, name, type, 0, true);
    f->is_constant = true;
    f->bits = bits;
    f->text = text;
    return f;
}
const il2::Type* type_of(FakeClass* k, bool byref) { return reinterpret_cast<const il2::Type*>(byref ? &k->ref_type : &k->type); }

FakeMethod* add_method_raw(FakeClass* k, const char* name, const il2::Type* returns, std::vector<const il2::Type*> params, void* code,
                           void (*invoker)(void*, const MethodInfo*, void*, void**, void*), int flags) {
    auto m = std::make_unique<FakeMethod>();
    m->name_text = name;
    m->param_types = std::move(params);
    m->code = m->virtual_code = code;
    m->invoker = invoker;
    m->name = m->name_text.c_str();
    m->owner = raw(k);
    m->returns = returns;
    m->params = m->param_types.data();
    m->flags = coop::u16(flags);
    m->param_count = coop::u8(m->param_types.size());
    for (FakeClass* p = k->parent; p && (flags & 0x40) && !m->overrides; p = p->parent)
        for (const auto& other : p->methods)
            if (other->name_text == name && other->param_count == m->param_count) m->overrides = other.get();
    k->methods.push_back(std::move(m));
    return k->methods.back().get();
}

void throw_managed(const std::string& text, const char* klass) {
    auto* e = new FakeException{raw(find(klass)), nullptr, text};
    g_world.thrown = text;
    throw Managed{e};
}

std::vector<const il2::Type*> types_of(const std::vector<const char*>& names) {
    std::vector<const il2::Type*> types;
    for (std::string n : names) {
        const bool byref = !n.empty() && n.back() == '&';
        if (byref) n.pop_back();
        types.push_back(type_of(find(n.c_str()), byref));
    }
    return types;
}

void dynamic_invoke(Object* delegate, std::vector<void*> args) {
    auto* d = static_cast<FakeDelegate*>(delegate);
    if (!assignable(klass(d->method->owner), klass(static_cast<Object*>(d->target)->klass)))
        throw_managed("System.Reflection.TargetException: Object does not match target type.");
    d->method->invoker(d->method->code, d->method, d->target, args.data(), nullptr);
}

Object* new_object(FakeClass* k) {
    auto* o = static_cast<Object*>(std::calloc(1, size_t(k->size) + 64));
    o->klass = raw(k);
    g_world.objects++;
    return o;
}
Object* new_unity(FakeClass* k) {
    Object* o = new_object(k);
    *reinterpret_cast<void**>(o + 1) = o;  // m_CachedPtr
    return o;
}
void kill(Object* o) { *reinterpret_cast<void**>(o + 1) = nullptr; }
void collect(Object* o) {
    for (auto& [handle, object] : g_world.handles)
        if (object == o && g_world.weak.contains(handle)) object = nullptr;
}

void start() {
    g_world.classes.clear();
    g_world.handles.clear();
    g_world.weak.clear();
    g_world = {};
    g_images.clear();

    const char* core = "mscorlib.dll";
    FakeClass* object = add(core, "System", "Object", nullptr);
    add_class(core, "System", "Void");
    FakeClass* string = add_class(core, "System", "String");
    string->size = 24;
    add_class(core, "System", "Type")->size = 32;
    add_value(core, "System", "Boolean", 1);
    add_value(core, "System", "Int32", 4);
    add_value(core, "System", "Single", 4);
    add_value(core, "System", "IntPtr", 8);
    add_value("UnityEngine.CoreModule.dll", "UnityEngine", "Vector3", 12);
    FakeClass* unity = add_class("UnityEngine.CoreModule.dll", "UnityEngine", "Object");
    add_field(unity, "m_CachedPtr", find("System.IntPtr"), 16);

    add_method_raw(object, "ToString", type_of(string), {}, reinterpret_cast<void*>(&to_string_dummy),
                   [](void*, const MethodInfo*, void* self, void**, void* result) {
                       *static_cast<il2::String**>(result) = il2::new_string(full_name(klass(static_cast<Object*>(self)->klass)));
                   },
                   0x40);
    add_method<Object*(Object*, il2::Array<Object*>*)>(find("System.Type"), "MakeGenericType", &make_generic, "System.Type", {"System.Type[]"}, 0x40);
    FakeClass* exception = add_class(core, "System", "Exception");
    add_method<il2::String*(Object*)>(exception, "ToString", &exception_to_string, "System.String", {}, 0x40);
    add_method<il2::String*(Object*)>(add_class(core, "System", "SilentException", exception), "ToString", &no_string, "System.String", {}, 0x40);
    add_class(core, "", "byte_pointer")->shown = "System.Byte*";

    FakeClass* delegate = add_class(core, "System", "Delegate");
    delegate->size = 112;
    for (auto [name, at] : {std::pair{"method_ptr", 16}, {"invoke_impl", 24}, {"method", 40}, {"extra_arg", 56}, {"method_code", 64}})
        add_field(delegate, name, find("System.IntPtr"), at);
    add_class(core, "System", "MulticastDelegate", delegate);

    il2::Api api;
    set(api.domain_get, +[]() { return reinterpret_cast<il2::Domain*>(&g_images); });
    set(api.domain_assembly_open, +[](il2::Domain*, const char* name) {
        auto it = g_images.find(name);
        return it == g_images.end() ? nullptr : reinterpret_cast<const il2::Assembly*>(&it->second);
    });
    set(api.assembly_get_image, +[](const il2::Assembly* a) { return reinterpret_cast<const il2::Image*>(a); });
    set(api.class_from_name, +[](const il2::Image* image, const char* space, const char* name) -> il2::Class* {
        for (const auto& k : g_world.classes)
            if (k->image == *reinterpret_cast<const std::string*>(image) && k->space == space && k->name == name && !k->outer && k->shown.empty()) return raw(k.get());
        return nullptr;
    });
    set(api.class_from_il2cpp_type, +[](const il2::Type* t) { return raw(fake_type(t).klass); });
    set(api.class_from_system_type, +[](Object* t) { return *reinterpret_cast<il2::Class**>(t + 1); });
    set(api.class_get_type, +[](il2::Class* k) { return type_of(klass(k)); });
    set(api.class_get_name, +[](il2::Class* k) { return klass(k)->name.c_str(); });
    set(api.class_get_namespace, +[](il2::Class* k) { return klass(k)->space.c_str(); });
    set(api.class_get_parent, +[](il2::Class* k) { return raw(klass(k)->parent); });
    set(api.class_get_declaring_type, +[](il2::Class* k) { return raw(klass(k)->outer); });
    set(api.class_get_element_class, +[](il2::Class* k) { return raw(klass(k)->element); });
    set(api.class_get_nested_types, +[](il2::Class* k, void** iter) { return raw(next(klass(k)->nested, iter)); });
    set(api.class_get_methods, +[](il2::Class* k, void** iter) -> const MethodInfo* { return next(klass(k)->methods, iter); });
    set(api.class_get_fields, +[](il2::Class* k, void** iter) { return reinterpret_cast<il2::FieldInfo*>(next(klass(k)->fields, iter)); });
    set(api.array_class_get, +[](il2::Class* k, coop::u32) { return raw(array_of(klass(k))); });
    set(api.class_is_assignable_from, +[](il2::Class* target, il2::Class* from) { return assignable(klass(target), klass(from)); });
    set(api.class_is_valuetype, +[](const il2::Class* k) { return klass(k)->is_value; });
    set(api.class_value_size, +[](il2::Class* k, coop::u32*) { return coop::i32(klass(k)->size - 16); });
    set(api.class_get_static_field_data, +[](const il2::Class* k) -> void* { return klass(k)->statics; });
    set(api.runtime_class_init, +[](il2::Class* k) { klass(k)->inits++; });
    set(api.field_get_name, +[](il2::FieldInfo* f) { return field(f)->name.c_str(); });
    set(api.field_get_type, +[](il2::FieldInfo* f) { return reinterpret_cast<const il2::Type*>(&field(f)->type); });
    set(api.field_get_offset, +[](il2::FieldInfo* f) { return size_t(field(f)->offset); });
    set(api.field_get_flags, +[](il2::FieldInfo* f) { return field(f)->is_constant ? 0x50 : field(f)->is_static ? 0x10 : 0; });
    set(api.field_static_get_value, +[](il2::FieldInfo* f, void* value) {
        if (field(f)->text) *static_cast<il2::String**>(value) = il2::new_string(field(f)->text);
        else std::memcpy(value, &field(f)->bits, size_t(field(f)->type.klass->size - 16));
    });
    set(api.method_get_name, +[](const MethodInfo* m) { return m->name; });
    set(api.method_get_class, +[](const MethodInfo* m) { return m->owner; });
    set(api.method_get_flags, +[](const MethodInfo* m, coop::u32*) { return coop::u32(m->flags); });
    set(api.method_get_param_count, +[](const MethodInfo* m) { return coop::u32(m->param_count); });
    set(api.method_get_param, +[](const MethodInfo* m, coop::u32 i) { return m->params[i]; });
    set(api.method_get_return_type, +[](const MethodInfo* m) { return m->returns; });
    set(api.type_get_name, +[](const il2::Type* t) {
        const std::string n = full_name(fake_type(t).klass) + (fake_type(t).byref ? "&" : "");
        return _strdup(n.c_str());
    });
    set(api.type_get_object, +[](const il2::Type* t) { return type_object(t); });
    set(api.free, +[](void* p) { std::free(p); });
    set(api.object_new, +[](il2::Class* k) { return new_object(klass(k)); });
    set(api.object_get_virtual_method, +[](Object* o, const MethodInfo* m) -> const MethodInfo* {
        for (FakeClass* k = klass(o->klass); k; k = k->parent)
            for (const auto& candidate : k->methods)
                if (candidate.get() == m || (candidate->name_text == m->name && candidate->param_count == m->param_count && (candidate->flags & 0x40))) return candidate.get();
        return m;
    });
    set(api.value_box, +[](il2::Class* k, void* data) { return box(klass(k), data); });
    set(api.array_new, +[](il2::Class* element, uintptr_t length) -> void* {
        FakeClass* k = array_of(klass(element));
        const size_t stride = klass(element)->is_value ? size_t(klass(element)->size - 16) : 8;
        auto* a = static_cast<il2::Array<int>*>(std::calloc(1, 32 + stride * length));
        a->klass = raw(k);
        a->length = length;
        return a;
    });
    set(api.runtime_invoke, &invoke);
    set(api.format_exception, +[](const il2::Exception* e, char* text, int size) {
        std::strncpy(text, reinterpret_cast<const FakeException*>(e)->text.c_str(), size_t(size));  // no end when it is longer
    });
    set(api.string_new_utf16, +[](const char16_t* text, coop::i32 length) {
        auto* s = static_cast<char*>(std::calloc(1, 24 + 2 * size_t(length)));
        reinterpret_cast<Object*>(s)->klass = raw(find("System.String"));
        std::memcpy(s + 16, &length, 4);
        std::memcpy(s + 20, text, 2 * size_t(length));
        g_world.strings++;
        return reinterpret_cast<il2::String*>(s);
    });
    set(api.string_length, +[](il2::String* s) { return *reinterpret_cast<coop::i32*>(reinterpret_cast<char*>(s) + 16); });
    set(api.string_chars, +[](il2::String* s) { return reinterpret_cast<char16_t*>(reinterpret_cast<char*>(s) + 20); });
    set(api.gchandle_new, +[](Object* o, bool) {
        void* h = std::malloc(8);
        g_world.handles[h] = o;
        return h;
    });
    set(api.gchandle_new_weakref, +[](Object* o, bool) {
        void* h = std::malloc(8);
        g_world.handles[h] = o;
        g_world.weak.insert(h);
        return h;
    });
    set(api.gchandle_get_target, +[](void* h) { return g_world.handles.at(h); });
    set(api.gchandle_free, +[](void* h) {
        if (!g_world.handles.erase(h)) std::abort();  // freed twice
        g_world.weak.erase(h);
    });
    set(api.gc_wbarrier_set_field, +[](Object*, void** at, void* value) {
        *at = value;
        g_world.barriers++;
    });
    set(api.resolve_icall, +[](const char*) -> void* { return nullptr; });
    il2::init(api);

    // Delegate types the tests use: System.Action, Action<int>.
    auto add_delegate_ctor = [](FakeClass* k) {
        add_method<void(FakeDelegate*, Object*, void*)>(k, ".ctor", &delegate_ctor, "System.Void", {"System.Object", "System.IntPtr"});
    };
    FakeClass* multicast = find("System.MulticastDelegate");
    FakeClass* action = add_class(core, "System", "Action", multicast);
    add_delegate_ctor(action);
    add_method<void(FakeDelegate*)>(action, "Invoke", +[](FakeDelegate* d, const MethodInfo*) {
        reinterpret_cast<void (*)(void*, const MethodInfo*)>(d->invoke_impl)(d->method_code, d->method);
    }, "System.Void", {}, 0x40);
    add_class(core, "", "T");
    FakeClass* action1 = add_class(core, "System", "Action`1", multicast);
    add_delegate_ctor(action1);
    add_method<void(FakeDelegate*, Object*)>(action1, "Invoke", +[](FakeDelegate*, Object*, const MethodInfo*) {}, "System.Void", {"T"}, 0x40);
    FakeClass* closed = add_closed(action1, {find("System.Int32")});
    add_delegate_ctor(closed);
    add_method<void(FakeDelegate*, int)>(closed, "Invoke", +[](FakeDelegate* d, int value, const MethodInfo*) {
        reinterpret_cast<void (*)(void*, int, const MethodInfo*)>(d->invoke_impl)(d->method_code, value, d->method);
    }, "System.Void", {"System.Int32"}, 0x40);
}

// ---- the hook backend of the tests: exchanges the code pointer of the method

namespace {
std::map<void*, MethodInfo*> g_redirected;
}

}  // namespace fake

namespace il2 {
static bool swap_code(void* target, void* detour, const int*, void** original, std::string& why) {
    for (const auto& k : fake::world().classes)
        for (const auto& m : k->methods)
            if (m->code == target) {
                if (m->name_text == "Unhookable") {
                    why = "its code is only 8 bytes long";
                    return false;
                }
                *original = target;
                m->code = detour;
                fake::g_redirected[target] = m.get();
                return true;
            }
    why = "no such code";
    return false;
}
static bool restore_code(void* target) {
    auto it = fake::g_redirected.find(target);
    if (it == fake::g_redirected.end()) return false;
    it->second->code = target;
    fake::g_redirected.erase(it);
    return true;
}
HookBackend hook_backend = {swap_code, restore_code};
void init() { fail("the tests start the layer with their own table"); }
}  // namespace il2
