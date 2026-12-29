#include "il2/runtime.hpp"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <thread>
#include <vector>

#include "base/log.hpp"
#include "il2/delegate.hpp"
#include "il2/direct.hpp"
#include "il2/symbols.hpp"

namespace il2 {

namespace {

struct State_ {
    bool ready = false;
    std::thread::id main;
    Class* unity_object = nullptr;
    i32 cached_ptr = -1;  // offset of UnityEngine.Object.m_CachedPtr
    std::vector<std::pair<const char*, const Image*>> images;
} g;

struct Core {  // symbols the layer itself needs
    IL2_CLASS unity_object = class_slot("UnityEngine.CoreModule.dll", "UnityEngine", "Object");
    IL2_FIELD cached_ptr = {&unity_object, "m_CachedPtr", "System.IntPtr", 0x10, false};
    IL2_METHOD make_generic = {&SystemType::il2_class, "MakeGenericType", "System.Type[]", "System.Type", nullptr, kVirtual};
    IL2_CLASS method_info = class_slot("mscorlib.dll", "System.Reflection", "MethodInfo");
    IL2_METHOD make_generic_method = {&method_info, "MakeGenericMethod", "System.Type[]", "System.Reflection.MethodInfo", nullptr, kVirtual};
    IL2_METHOD to_string = {slot_of<Object>(), "ToString", "", "System.String", nullptr, kVirtual};
    IL2_METHOD equals = {slot_of<Object>(), "Equals", "System.Object", "System.Boolean", nullptr, kVirtual};
    IL2_METHOD get_hash_code = {slot_of<Object>(), "GetHashCode", "", "System.Int32", nullptr, kVirtual};
};

[[noreturn]] void raise(Error::Kind kind, std::string text) { throw Error(kind, std::move(text)); }

void require_ready() {
    if (!g.ready) raise(Error::Kind::Other, "the game's runtime is not available (not started yet, or shutting down)");
    if (std::this_thread::get_id() != g.main && !COOP_MUT("other_threads_pass")) raise(Error::Kind::Other, "called from another thread than the game's main thread");
}

std::string param_names(const MethodInfo* m) {
    std::string all;
    for (u32 i = 0, n = api.method_get_param_count(m); i < n; i++) all += (i ? "," : "") + detail::type_name(api.method_get_param(m, i));
    return all;
}

/// Type names without their namespaces: "List<Sosig>, Single".
std::string shorten(const char* names) {
    std::string out;
    size_t word = 0;  // where the current dotted name starts in `out`
    for (const char* c = names; *c; c++) {
        if (*c == '.') {
            out.resize(word);
            continue;
        }
        out += *c;
        if (*c == ',') out += ' ';
        if (*c == ',' || *c == '<' || *c == '>' || *c == '[') word = out.size();
    }
    return out;
}

}  // namespace

// ---- texts

void fail(const char* format, ...) {
    char text[1024];
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof text, format, args);
    va_end(args);
    raise(Error::Kind::Other, text);
}

namespace detail {

std::string type_name(const Type* type) {
    char* text = api.type_get_name(type);
    std::string result = text ? text : "?";
    if (text) api.free(text);
    return result;
}

FieldInfo* field_named(Class* klass, const char* name) {
    void* iter = nullptr;
    while (FieldInfo* f = api.class_get_fields(klass, &iter))
        if (std::strcmp(api.field_get_name(f), name) == 0) return f;
    return nullptr;
}

void bad_index(long long index, long long size, const char* what) { fail("index %lld is outside the %s of %lld", index, what, size); }

void null_access(const char* what) { raise(Error::Kind::NullObject, std::string("the ") + what + " is null"); }

void bad_cast(const Object* o, const ClassSlot& wanted) {
    raise(Error::Kind::BadCast, "a " + class_name(o) + " is not a " + describe(wanted));
}

bool is_a(const Object* o, Class* klass) { return o->klass == klass || api.class_is_assignable_from(klass, o->klass); }

void store_reference(void* field, const void* value) {
    if (COOP_MUT("no_write_barrier")) *static_cast<const void**>(field) = value;
    else api.gc_wbarrier_set_field(nullptr, static_cast<void**>(field), const_cast<void*>(value));
}

}  // namespace detail

std::string describe(const ClassSlot& slot) {
    if (slot.is == ClassSlot::Is::Array) return describe(*slot.of) + "[]";
    if (slot.is == ClassSlot::Is::Named) {
        std::string text = std::string(slot.space) + (*slot.space ? "." : "") + slot.name;
        std::replace(text.begin(), text.end(), '/', '+');
        return text;
    }
    std::string text = describe(*slot.of);
    text.resize(std::min(text.size(), text.rfind('`')));
    text += '<';
    for (const ClassSlot* const* a = slot.arguments; *a; a++) text += (a == slot.arguments ? "" : ", ") + describe(**a);
    return text + '>';
}

std::string describe(const MethodSlot& slot) {
    std::string text = describe(*slot.owner) + "." + slot.name;
    for (const ClassSlot* const* a = slot.generics; a && *a; a++) text += (a == slot.generics ? "<" : ", ") + describe(**a);
    return text + (slot.generics ? ">(" : "(") + shorten(slot.params) + ")";
}

std::string describe(const FieldSlot& slot) { return describe(*slot.owner) + "." + slot.name; }

namespace {
std::string name_of(Class* k) {
    if (k == nullptr) return "?";
    if (Class* outer = api.class_get_declaring_type(k)) return name_of(outer) + "+" + api.class_get_name(k);
    const char* space = api.class_get_namespace(k);
    return std::string(space ? space : "") + (space && *space ? "." : "") + api.class_get_name(k);
}
}  // namespace

std::string class_name(const Object* o) { return o ? name_of(o->klass) : "null"; }

// ---- finding symbols. Each finder returns the result, or null with the reason in `why`.

namespace {

const Image* find_image(const char* name) {
    for (const auto& [known, image] : g.images)
        if (known == name || std::strcmp(known, name) == 0) return image;
    const Assembly* assembly = api.domain_assembly_open(api.domain_get(), name);
    const Image* image = assembly ? api.assembly_get_image(assembly) : nullptr;
    g.images.push_back({name, image});
    return image;
}

/// Does this game have a class that a member needs, and does it look the same? The reason begins with its name.
bool class_fits(const ClassSlot* slot, std::string& why) {
    if (slot == nullptr || slot->klass != nullptr) return true;
    try {
        resolve(*slot);
        return true;
    } catch (const Error& e) {
        why = e.text;
        return false;
    }
}

/// A closed generic class has the methods and fields of its definition in the same order, but only the definition
/// writes the types the way the slots have them: "T".
Class* definition_of(const ClassSlot& slot, Class* klass) { return slot.is == ClassSlot::Is::Closed ? resolve(*slot.of) : klass; }

bool layout_fits(const ClassSlot& slot, Class* klass, std::string& why) {
    if (slot.size == 0 || COOP_MUT("layout_not_compared")) return true;
    const i32 size = api.class_value_size(klass, nullptr);
    if (size != i32(slot.size)) {
        why = "is " + std::to_string(size) + " bytes in this game, " + std::to_string(slot.size) + " in the mod";
        return false;
    }
    Class* definition = slot.members ? definition_of(slot, klass) : klass;
    for (const Member* m = slot.members; m && m->name; m++) {
        FieldInfo* field = detail::field_named(klass, m->name);
        FieldInfo* pattern = detail::field_named(definition, m->name);
        if (field == nullptr || pattern == nullptr) {
            why = std::string("has no field ") + m->name + " in this game";
            return false;
        }
        const size_t at = api.field_get_offset(field) - sizeof(Object);  // counted from the start of a box
        if (at != m->offset) {
            why = std::string("has its field ") + m->name + " at " + std::to_string(at) + " in this game, at " + std::to_string(m->offset) + " in the mod";
            return false;
        }
        const std::string type = detail::type_name(api.field_get_type(pattern));
        if (m->type && type != m->type && !COOP_MUT("member_type_ignored")) {
            why = std::string("its field ") + m->name + " is a " + type + " in this game, a " + m->type + " in the mod";
            return false;
        }
        if (!class_fits(m->value, why)) return false;
    }
    return true;
}

/// Type objects of a null-terminated list of slots, as the arguments of MakeGenericType.
Array<SystemType*>* type_objects(const ClassSlot* const* slots) {
    int count = 0;
    while (slots[count]) count++;
    auto* types = static_cast<Array<SystemType*>*>(api.array_new(class_of<SystemType>(), uintptr_t(count)));
    for (int i = 0; i < count; i++) (*types)[i] = type_object(*slots[i]);
    return types;
}

Class* close_generic(const ClassSlot& slot, std::string& why) {
    void* args[] = {type_objects(slot.arguments)};
    Object* closed = invoke(Core::make_generic, type_object(*slot.of), args);
    Class* klass = closed ? api.class_from_system_type(closed) : nullptr;
    if (klass == nullptr) why = "could not be built from its generic type";
    return klass;
}

/// "Player", or a path from the outermost type to a nested one: "Facility/Config".
Class* find_named(const ClassSlot& slot, std::string& why) {
    const Image* image = find_image(slot.image);
    if (image == nullptr) {
        why = std::string("no assembly ") + slot.image;
        return nullptr;
    }
    std::string_view path = slot.name;
    Class* klass = nullptr;
    while (!path.empty()) {
        const std::string part(path.substr(0, path.find('/')));
        path.remove_prefix(std::min(path.size(), part.size() + 1));
        if (klass == nullptr) {
            klass = api.class_from_name(image, slot.space, part.c_str());
        } else {
            Class* outer = klass;
            void* iter = nullptr;
            while ((klass = api.class_get_nested_types(outer, &iter)) && part != api.class_get_name(klass)) {}
        }
        if (klass == nullptr) {
            why = std::string("no such class in ") + slot.image;
            return nullptr;
        }
    }
    return klass;
}

Class* find_class(const ClassSlot& slot, std::string& why) {
    Class* klass = nullptr;
    switch (slot.is) {
        case ClassSlot::Is::Named: klass = find_named(slot, why); break;
        case ClassSlot::Is::Closed: klass = close_generic(slot, why); break;
        case ClassSlot::Is::Array: klass = api.array_class_get(resolve(*slot.of), 1); break;
    }
    if (klass != nullptr && !layout_fits(slot, klass, why)) return nullptr;
    return klass;
}

bool signature_fits(const MethodInfo* m, const MethodSlot& slot) {
    if (COOP_MUT("signature_ignored")) return true;
    return m->open_generic() == (slot.generics != nullptr) && bool(m->flags & detail::kStaticMember) == bool(slot.flags & kStatic) && param_names(m) == slot.params;
}

/// Looks in one class.
const MethodInfo* find_method(const MethodSlot& slot, std::string& why) {
    if (!class_fits(slot.owner, why)) return nullptr;
    for (const ClassSlot* const* v = slot.values; v && *v; v++)
        if (!class_fits(*v, why)) return nullptr;
    Class* owner = slot.owner->klass;
    const bool closed = slot.owner->is == ClassSlot::Is::Closed;
    Class* pattern = definition_of(*slot.owner, owner);
    void *iter = nullptr, *twin_iter = nullptr;
    std::string others;
    while (const MethodInfo* m = api.class_get_methods(pattern, &iter)) {
        const MethodInfo* twin = closed ? api.class_get_methods(owner, &twin_iter) : m;
        if (std::strcmp(api.method_get_name(m), slot.name) != 0) continue;
        if (!signature_fits(m, slot)) {
            others += (others.empty() ? "" : ", ") + std::string(slot.name) + "(" + shorten(param_names(m).c_str()) + ")";
            continue;
        }
        // Conversion operators differ in nothing else, so the search goes on.
        const std::string returns = detail::type_name(api.method_get_return_type(m));
        if (returns != slot.returns) {
            why = "returns " + returns + " in this game, " + slot.returns + " in the mod";
            if (COOP_MUT("first_conversion_wins")) return nullptr;
            continue;
        }
        if (twin == nullptr || std::strcmp(api.method_get_name(twin), slot.name) != 0) {
            why = "the closed generic class does not have it";
            return nullptr;
        }
        if (slot.generics == nullptr) return twin;
        void* args[] = {type_objects(slot.generics)};
        Object* closed_method = invoke(Core::make_generic_method, api.method_get_object(twin, owner), args);
        twin = closed_method ? api.method_get_from_reflection(closed_method) : nullptr;
        if (twin == nullptr) why = "could not be built for these type arguments";
        return twin;
    }
    if (why.empty()) why = others.empty() ? "no method of that name" : "this game has " + others;
    return nullptr;
}

/// Fills in the offset. For static fields it is the one inside the memory of the class.
bool find_field(const FieldSlot& slot, std::string& why) {
    if (!class_fits(slot.owner, why)) return false;
    Class* owner = slot.owner->klass;
    FieldInfo* field = detail::field_named(owner, slot.name);
    FieldInfo* pattern = detail::field_named(definition_of(*slot.owner, owner), slot.name);
    if (field == nullptr || pattern == nullptr) {
        why = "no field of that name";
        return false;
    }
    const std::string type = detail::type_name(api.field_get_type(pattern));
    if (type != slot.type && !COOP_MUT("field_type_ignored")) {
        why = "is a " + type + " in this game, a " + slot.type + " in the mod";
        return false;
    }
    const int flags = api.field_get_flags(field);
    if ((flags & detail::kLiteral) && !COOP_MUT("constant_has_memory")) {
        why = "is a constant in this game";
        return false;
    }
    if (bool(flags & detail::kStaticMember) != slot.is_static) {
        why = slot.is_static ? "is not static in this game" : "is static in this game";
        return false;
    }
    if (!COOP_MUT("struct_in_field_ignored") && !class_fits(slot.value, why)) return false;
    const auto offset = i32(api.field_get_offset(field));
    if (offset < 0 || (!slot.is_static && offset < i32(sizeof(Object)))) {
        why = "has no fixed place in memory";
        return false;
    }
    if (COOP_MUT("lookup_starts_class") && slot.is_static) api.runtime_class_init(owner);
    slot.offset = COOP_MUT("dumped_offset_used") && slot.dumped >= 0 ? slot.dumped : offset;
    slot.state = slot.dumped >= 0 && slot.dumped != offset ? State::Moved : State::Ok;
    return true;
}

[[noreturn]] void missing(const std::string& what, const std::string& why) {
    raise(Error::Kind::MissingSymbol, what + ": " + why);
}

/// What compiled C# does before it touches statics. Not while symbols are only looked up: the game
/// decides when its classes start.
void run_static_constructor(const ClassSlot& owner, const std::string& for_what) {
    try {
        api.runtime_class_init(owner.klass);
    } catch (...) {
        fail("%s: the static constructor of its class failed", for_what.c_str());
    }
}

}  // namespace

Class* resolve(const ClassSlot& slot) {
    if (slot.klass) return slot.klass;
    require_ready();
    std::string why;
    Class* klass = find_class(slot, why);
    slot.state = klass ? State::Ok : State::Missing;
    if (klass == nullptr) missing(describe(slot), why);
    return slot.klass = klass;
}

const MethodInfo* resolve(const MethodSlot& slot) {
    if (slot.method) return slot.method;
    require_ready();
    slot.state = State::Missing;
    std::string why;
    const MethodInfo* method = find_method(slot, why);
    if (method == nullptr) missing(describe(slot), why);
    slot.state = State::Ok;
    return slot.method = method;
}

void resolve(const FieldSlot& slot) {
    if (slot.offset >= 0) return;
    require_ready();
    slot.state = State::Missing;
    std::string why;
    if (!find_field(slot, why)) missing(describe(slot), why);
}

SystemType* type_object(const ClassSlot& slot) {
    return static_cast<SystemType*>(api.type_get_object(api.class_get_type(slot.klass ? slot.klass : resolve(slot))));
}

// ---- calls

namespace {

/// What the exception's own ToString says: type, message, the exceptions inside and the stack. The exported functions
/// for this know nothing of the stack.
std::string text_of(Exception* exception) {
    auto* o = reinterpret_cast<Object*>(exception);
    Exception* another = nullptr;
    const MethodInfo* to_string = api.object_get_virtual_method(o, resolve(Core::to_string));
    const Object* said = COOP_MUT("stack_not_asked") ? nullptr : api.runtime_invoke(to_string, o, nullptr, &another);
    if (another != nullptr || said == nullptr) {
        char text[1024] = "";
        api.format_exception(exception, text, sizeof text - 1);  // writes no end when the text is longer
        return text;
    }
    std::string text = to_utf8(reinterpret_cast<const String*>(said));
    // Behind every method stands where in which file it is, which nobody knows here.
    constexpr std::string_view nowhere = " [0x00000] in <00000000000000000000000000000000>:0 ";
    for (size_t at = 0; (at = text.find(nowhere, at)) != std::string::npos;) text.erase(at, nowhere.size());
    return text;
}

Object* run(const MethodSlot& slot, const MethodInfo* method, const void* self, void* const* args) {
    Exception* error = nullptr;
    Object* result = api.runtime_invoke(method, const_cast<void*>(self), const_cast<void**>(args), &error);
    if (error && !COOP_MUT("exception_dropped")) [[unlikely]] detail::throw_managed(slot, error);
    return result;
}

/// The checks on `this`. runtime_invoke makes none of them.
void check_self(const MethodSlot& slot, const Object* o) {
    if (o->klass != slot.seen) [[unlikely]] {
        if (!detail::is_a(o, slot.owner->klass) && !COOP_MUT("wrong_class_passes")) raise(Error::Kind::BadCast, describe(slot) + ": called on a " + class_name(o));
        slot.seen_unity = g.unity_object && detail::is_a(o, g.unity_object);
        slot.seen = o->klass;
    }
    if (slot.seen_unity && native(static_cast<const UnityBase*>(o)) == nullptr && !COOP_MUT("destroyed_passes")) [[unlikely]] {
        // A constructor (".ctor") runs before the engine has its side of the object.
        if (slot.name[0] == '.' && !COOP_MUT("newborn_is_dead")) return;
        raise(Error::Kind::DeadObject, describe(slot) + ": this " + class_name(o) + " has been destroyed");
    }
}

/// Virtual and not final. That can be so in this game and not in the one that the headers are from.
bool overridable(const MethodInfo* method) { return (method->flags & 0x60) == 0x40 && !COOP_MUT("dispatch_as_before"); }

Object* call(const MethodSlot& slot, const void* self, void* const* args, bool dispatch) {
    require_ready();
    const MethodInfo* method = slot.method ? slot.method : resolve(slot);
    if (!(slot.flags & kStatic)) {
        if (self == nullptr && !COOP_MUT("null_passes")) [[unlikely]] raise(Error::Kind::NullObject, describe(slot) + ": called on null");
        if (!(slot.flags & kOnValue)) {
            auto* o = static_cast<Object*>(const_cast<void*>(self));
            check_self(slot, o);
            if (dispatch && (slot.flags & kVirtual || overridable(method)) && !COOP_MUT("no_dispatch")) {
                method = api.object_get_virtual_method(o, method);
                // A boxed struct that implements the interface: its own method wants the struct.
                if (api.class_is_valuetype(api.method_get_class(method)) && !COOP_MUT("box_is_this")) self = o + 1;
            }
        }
    }
    return run(slot, method, self, args);
}

}  // namespace

Object* invoke(const MethodSlot& slot, const void* self, void* const* args) { return call(slot, self, args, true); }
Object* invoke_exact(const MethodSlot& slot, const void* self, void* const* args) { return call(slot, self, args, false); }

void detail::throw_managed(const MethodSlot& slot, Exception* exception) {
    raise(Error::Kind::Managed, describe(slot) + ": " + coop::log::plain(text_of(exception)));
}

const void* detail::content(const MethodSlot& slot, const Object* box) {
    if (box == nullptr) fail("%s: returned no value", describe(slot).c_str());
    return box + 1;
}

bool detail::is_raw_pointer(const char* types, int index) {
    if (COOP_MUT("pointers_are_values")) return false;
    int depth = 0;  // commas inside of <> and [] separate no types
    char last = 0;
    for (; *types; types++) {
        if (*types == ',' && depth == 0) {
            if (index == 0) break;
            index--;
        }
        depth += (*types == '<' || *types == '[') - (*types == '>' || *types == ']');
        last = *types;
    }
    return index == 0 && last == '*';
}

void detail::prepare_direct(const MethodSlot& slot) {
    const MethodInfo* method = resolve(slot);
    if (method->code == nullptr) fail("%s has no code to call directly", describe(slot).c_str());
    if (method->fully_shared()) fail("%s: fully shared generic code cannot be called directly", describe(slot).c_str());
    if (slot.flags & kStatic) run_static_constructor(*slot.owner, describe(slot));
    slot.direct_ready = true;
}

Object* allocate(const ClassSlot& slot) {
    require_ready();
    Object* o = api.object_new(slot.klass ? slot.klass : resolve(slot));
    if (o == nullptr) fail("%s: could not be created: its static constructor failed", describe(slot).c_str());
    return o;
}

char* field_slow(const FieldSlot& slot, const void* self) {
    if (self == nullptr) raise(Error::Kind::NullObject, describe(slot) + ": read on null");
    resolve(slot);
    return const_cast<char*>(static_cast<const char*>(self)) + slot.offset;
}

char* static_field_slow(const FieldSlot& slot) {
    resolve(slot);
    if (!COOP_MUT("class_not_started")) run_static_constructor(*slot.owner, describe(slot));
    slot.address = static_cast<char*>(api.class_get_static_field_data(slot.owner->klass)) + slot.offset;
    return slot.address;
}

// ---- strings and objects

int String::size() const {
    if (detail::is_null(this)) detail::null_access("string");
    return api.string_length(const_cast<String*>(this));
}
const char16_t* String::data() const {
    if (detail::is_null(this)) detail::null_access("string");
    return api.string_chars(const_cast<String*>(this));
}

std::string to_utf8(const String* s) {
    std::string out;
    if (s == nullptr) return out;
    const std::u16string_view text = s->view();
    out.reserve(text.size());
    for (size_t i = 0; i < text.size(); i++) {
        u32 c = text[i];
        if (!COOP_MUT("pairs_are_split") && c >= 0xD800 && c < 0xDC00 && i + 1 < text.size() && text[i + 1] >= 0xDC00 && text[i + 1] < 0xE000)
            c = 0x10000 + ((c - 0xD800) << 10) + (text[++i] - 0xDC00u);
        else if (c >= 0xD800 && c < 0xE000) c = 0xFFFD;
        if (c < 0x80) out += char(c);
        else if (c < 0x800) (out += char(0xC0 | c >> 6)) += char(0x80 | (c & 63));
        else if (c < 0x10000) ((out += char(0xE0 | c >> 12)) += char(0x80 | (c >> 6 & 63))) += char(0x80 | (c & 63));
        else (((out += char(0xF0 | c >> 18)) += char(0x80 | (c >> 12 & 63))) += char(0x80 | (c >> 6 & 63))) += char(0x80 | (c & 63));
    }
    return out;
}

String* new_string(std::u16string_view text) {
    require_ready();
    return api.string_new_utf16(text.data() ? text.data() : u"", i32(text.size()));
}

String* new_string(std::string_view utf8) {
    std::u16string out;
    out.reserve(utf8.size());
    for (size_t i = 0; i < utf8.size();) {
        const auto lead = u8(utf8[i]);
        const int extra = lead < 0x80 ? 0 : lead >= 0xF0 && lead < 0xF5 ? 3 : lead >= 0xE0 ? 2 : lead >= 0xC2 ? 1 : -1;
        u32 c = extra < 0 || lead >= 0xF5 ? 0xFFFD : extra == 0 ? lead : u32(lead & (0x3F >> extra));
        size_t used = 1;
        for (int k = 0; k < extra && c != 0xFFFD; k++, used++) {
            if (i + used >= utf8.size() || (u8(utf8[i + used]) & 0xC0) != 0x80) {
                c = 0xFFFD;
                break;
            }
            c = c << 6 | (u8(utf8[i + used]) & 0x3Fu);
        }
        i += used;
        if (c >= 0x10000 && c <= 0x10FFFF) {
            out += char16_t(0xD800 + ((c - 0x10000) >> 10));
            out += char16_t(0xDC00 + ((c - 0x10000) & 0x3FF));
        } else {
            out += c > 0x10FFFF || (c >= 0xD800 && c < 0xE000) ? u'\uFFFD' : char16_t(c);
        }
    }
    return new_string(std::u16string_view(out));
}

String* Object::ToString() { return reinterpret_cast<String*>(invoke(Core::to_string, this, nullptr)); }
bool Object::Equals(Object* other) {
    void* args[] = {other};
    return invoke_as<bool>(Core::equals, this, args);
}
i32 Object::GetHashCode() { return invoke_as<i32>(Core::get_hash_code, this, nullptr); }

// ---- Unity objects

void* native(const UnityBase* o) {
    if (o == nullptr) return nullptr;
    if (g.cached_ptr < 0) [[unlikely]] {
        resolve(Core::cached_ptr);
        g.cached_ptr = Core::cached_ptr.offset;
    }
    return *reinterpret_cast<void* const*>(reinterpret_cast<const char*>(o) + g.cached_ptr);
}
bool alive(const UnityBase* o) { return native(o) != nullptr; }
bool alive(const Object* o) {
    if (o == nullptr) return false;
    if (g.unity_object == nullptr) g.unity_object = resolve(Core::unity_object);
    return !detail::is_a(o, g.unity_object) || native(static_cast<const UnityBase*>(o)) != nullptr;
}

// ---- start and end

void init(const Api& table) {
    api = table;
    g = {};
    detail::forget_all();
    detail::forget_callbacks();
    g.ready = true;
    g.main = std::this_thread::get_id();
    // The part of MethodInfo that is read directly must be where the exported getters read it.
    const MethodInfo* m = resolve(Core::to_string);
    if (m->code == nullptr || m->name != api.method_get_name(m) || m->owner != api.method_get_class(m) ||
        m->flags != api.method_get_flags(m, nullptr) || m->param_count != api.method_get_param_count(m)) {
        g.ready = false;
        fail("the runtime's MethodInfo has another layout than this layer knows");
    }
    g.unity_object = resolve(Core::unity_object);
    resolve(Core::cached_ptr);
    g.cached_ptr = Core::cached_ptr.offset;
}

void detach() { g.ready = false; }
bool ready() { return g.ready; }

}  // namespace il2
