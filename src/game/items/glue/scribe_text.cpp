#include "gen/Footlong.Content.System/ExternalReference.hpp"
#include "gen/Footlong/AdjustableStock_SavedState.hpp"
#include "gen/Footlong/AttachmentMount_SavedState.hpp"
#include "gen/Footlong/BoltActionFirearm_SavedState.hpp"
#include "gen/Footlong/BreachLoadingFirearm_SavedState.hpp"
#include "gen/Footlong/CHIP_SavedState.hpp"
#include "gen/Footlong/CompoundObjectState.hpp"
#include "gen/Footlong/CompoundObjectState_ComponentState.hpp"
#include "gen/Footlong/CompoundObjectState_ObjectState.hpp"
#include "gen/Footlong/CompoundObjectState_SavedTransform.hpp"
#include "gen/Footlong/DustCover_SavedState.hpp"
#include "gen/Footlong/Flagtachment_SavedState.hpp"
#include "gen/Footlong/FoldingSight_SavedState.hpp"
#include "gen/Footlong/FoldingStock_SavedState.hpp"
#include "gen/Footlong/GridStorage_SavedState.hpp"
#include "gen/Footlong/ISavableState.hpp"
#include "gen/Footlong/Magazine_SavedState.hpp"
#include "gen/Footlong/MagazineCarrierLifter_SavedState.hpp"
#include "gen/Footlong/MagazineWell_SavedState.hpp"
#include "gen/Footlong/MenuToggleableVisuals_SavedState.hpp"
#include "gen/Footlong/Pocket_SavedState.hpp"
#include "gen/Footlong/QDMuzzleInteraction_SavedState.hpp"
#include "gen/Footlong/ReflexSight_SavedState.hpp"
#include "gen/Footlong/Revolver_SavedState.hpp"
#include "gen/Footlong/RevolverSpeedloader_SavedState.hpp"
#include "gen/Footlong/Round.hpp"
#include "gen/Footlong/RoundData_SavedState.hpp"
#include "gen/Footlong/SavedStateBase.hpp"
#include "gen/Footlong/Scope_SavedState.hpp"
#include "gen/Footlong/SelfLoadingFirearm_SavedState.hpp"
#include "gen/Footlong/SerializableObjectRoot.hpp"
#include "gen/Footlong/SerializableObjectRoot_ObjectEntry.hpp"
#include "gen/Footlong/StoreBox_SavedStoreBoxState.hpp"
#include "gen/Footlong/StripperClip_SavedState.hpp"
#include "gen/Footlong/StripperClipSocket_SavedState.hpp"
#include "gen/Footlong/TangentSight_SavedState.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "il2/il2.hpp"

#include "game/items/glue/scribe_text.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <unordered_map>
#include <vector>

#include "base/hash.hpp"
#include "base/mutation.hpp"
#include "game/content.hpp"

namespace coop::items {

namespace g = ::game;

namespace {

using il2::api;

constexpr int kPublic = 6, kAccess = 7, kStatic = 0x10;
constexpr size_t kFirstElement = 32;  // of an array

enum class Kind : u8 {
    Number, Whole, Truth, Words, Choice, Reference,
    Numbers, Wholes,    // a vector: [1.0,2.0]
    Object, Value,      // a class, a struct
    Array, List,
    Thing, Part,        // an object of a group, and one of its components
};

struct Plan;
struct Type {
    Kind kind{};
    int count = 0;                   // Numbers, Wholes
    il2::Class* klass = nullptr;
    const Plan* plan = nullptr;      // Object, Value
    const Type* element = nullptr;   // Array, List
    il2::Class* element_class = nullptr;
    size_t step = 0;                 // from one element to the next
    size_t items = 0, size = 0;      // List: its fields
    std::vector<std::pair<i32, std::string>> names;  // Choice
};
struct Member {
    std::string name;
    size_t offset = 0;  // from the start of the object, also for a struct in its box
    const Type* type = nullptr;
};
struct Plan {
    std::vector<Member> members;
    bool has_version = false;  // of a state: the last member, and the same for all of its class
    int version = -1;
};

const Type& type_of(il2::Class*);

std::string full_name(il2::Class* k) {
    char* text = api.type_get_name(api.class_get_type(k));
    std::string s = text;
    api.free(text);
    return s;
}

bool derives_from(il2::Class* k, il2::Class* from) {
    for (; k; k = api.class_get_parent(k))
        if (k == from) return true;
    return false;
}

/// The members that the converter would write, in its order: fields, then properties, those of the class before those of its
/// base.
const Plan& plan_of(il2::Class* klass) {
    static auto& known = *new std::unordered_map<il2::Class*, std::unique_ptr<Plan>>;
    std::unique_ptr<Plan>& plan = known[klass];
    if (plan) return *plan;
    plan = std::make_unique<Plan>();
    Plan& p = *plan;
    p.has_version = derives_from(klass, il2::class_of<g::SavedStateBase>());
    try {
        for (il2::Class* k = klass; k && k != il2::class_of<il2::Object>() && k != il2::class_of<g::SavedStateBase>(); k = api.class_get_parent(k)) {
            if (!std::strcmp(api.class_get_name(k), "ValueType")) break;
            for (const bool properties : {false, true}) {
                void* at = nullptr;
                while (il2::FieldInfo* f = api.class_get_fields(k, &at)) {
                    const int flags = api.field_get_flags(f);
                    std::string name = api.field_get_name(f);
                    const bool property = name.starts_with("<") && name.ends_with(">k__BackingField");
                    if ((flags & kStatic) || property != properties || (!property && (flags & kAccess) != kPublic)) continue;
                    if (property) name = name.substr(1, name.find('>') - 1);
                    p.members.push_back({name, api.field_get_offset(f), &type_of(api.class_from_il2cpp_type(api.field_get_type(f)))});
                }
            }
        }
    } catch (...) {
        known.erase(klass);
        throw;
    }
    return p;
}

const Type& type_of(il2::Class* klass) {
    static auto& known = *new std::unordered_map<il2::Class*, std::unique_ptr<Type>>;
    if (const auto it = known.find(klass); it != known.end()) return *it->second;
    auto type = std::make_unique<Type>();
    Type& t = *type;
    t.klass = klass;
    const std::string name = full_name(klass);
    const auto elements = [&](il2::Class* of) {
        t.element_class = of;
        t.element = &type_of(of);
        u32 align = 0;
        t.step = api.class_is_valuetype(of) ? size_t(api.class_value_size(of, &align)) : sizeof(void*);
    };
    if (name == "System.Single") t.kind = Kind::Number;
    else if (name == "System.Int32") t.kind = Kind::Whole;
    else if (name == "System.Boolean") t.kind = Kind::Truth;
    else if (name == "System.String") t.kind = Kind::Words;
    else if (name == "Footlong.Content.ExternalReference") t.kind = Kind::Reference;
    else if (name == "UnityEngine.Vector3") t.kind = Kind::Numbers, t.count = 3;
    else if (name == "UnityEngine.Quaternion") t.kind = Kind::Numbers, t.count = 4;
    else if (name == "UnityEngine.Vector2Int") t.kind = Kind::Wholes, t.count = 2;
    else if (klass == il2::class_of<g::CompoundObjectState_ObjectState>()) t.kind = Kind::Thing;
    else if (klass == il2::class_of<g::CompoundObjectState_ComponentState>()) t.kind = Kind::Part;
    else if (name.ends_with("[]")) t.kind = Kind::Array, elements(api.class_get_element_class(klass));
    else if (name.starts_with("System.Collections.Generic.List<")) {
        t.kind = Kind::List;
        void* at = nullptr;
        while (il2::FieldInfo* f = api.class_get_fields(klass, &at)) {
            if (!std::strcmp(api.field_get_name(f), "_size")) t.size = api.field_get_offset(f);
            if (std::strcmp(api.field_get_name(f), "_items")) continue;
            t.items = api.field_get_offset(f);
            elements(api.class_get_element_class(api.class_from_il2cpp_type(api.field_get_type(f))));
        }
        if (!t.items || !t.size) il2::fail("%s is no list", name.c_str());
    } else if (il2::Class* parent = api.class_get_parent(klass); parent && !std::strcmp(api.class_get_name(parent), "Enum")) {
        t.kind = Kind::Choice;
        u32 align = 0;
        if (api.class_value_size(klass, &align) != 4) il2::fail("%s is no whole number", name.c_str());
        for (i32 v = 0; v < 32; v++) {
            std::string of_it = il2::to_utf8(api.value_box(klass, &v)->ToString());
            if (std::isalpha(u8(of_it[0])) && of_it.find(',') == of_it.npos) t.names.push_back({v, std::move(of_it)});
        }
    } else if (name.starts_with("System.") || name.find('<') != name.npos) {
        il2::fail("nothing is known about %s", name.c_str());
    } else {
        t.kind = api.class_is_valuetype(klass) ? Kind::Value : Kind::Object;
    }
    const Type& there = *(known[klass] = std::move(type));
    if (there.kind == Kind::Object || there.kind == Kind::Value) {
        try {
            const_cast<Type&>(there).plan = &plan_of(klass);  // which can lead back to here
        } catch (...) {
            known.erase(klass);
            throw;
        }
    }
    return there;
}

// ---- writing

/// As System.Single.ToString("R"): seven digits if they are enough, else nine; what is in the middle goes away from zero.
void put_number(std::string& out, float v) {
    if (v == 0) {
        out += "0.0";
        return;
    }
    if (v == 1) {
        out += "1.0";
        return;
    }
    if (!std::isfinite(v)) {
        out += std::isnan(v) ? "\"NaN\"" : v > 0 ? "\"Infinity\"" : "\"-Infinity\"";
        return;
    }
    char text[32];
    const double a_little_more = std::nextafter(double(v), v > 0 ? HUGE_VAL : -HUGE_VAL);
    std::snprintf(text, sizeof text, "%.7G", a_little_more);
    if (std::strtof(text, nullptr) != v && !COOP_MUT("seven_digits")) std::snprintf(text, sizeof text, "%.9G", a_little_more);
    out += text;
    if (!std::strpbrk(text, ".E")) out += ".0";
}

void put_whole(std::string& out, i32 v) {
    char text[16];
    std::snprintf(text, sizeof text, "%d", v);
    out += text;
}

void put_words(std::string& out, il2::String* words) {
    if (!words) {
        out += "null";
        return;
    }
    out += '"';
    for (const char c : il2::to_utf8(words)) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            default:
                if (u8(c) >= 0x20) out += c;
                else {
                    char text[8];
                    std::snprintf(text, sizeof text, "\\u%04x", unsigned(u8(c)));
                    out += text;
                }
        }
    }
    out += '"';
}

void put(std::string& out, const Type&, const char* at);

void put_members(std::string& out, const Plan& plan, const char* object) {
    out += '{';
    for (const Member& m : plan.members) {
        if (out.back() != '{') out += ',';
        out += '"';
        out += m.name;
        out += "\":";
        put(out, *m.type, object + m.offset);
    }
    if (plan.has_version) {
        if (plan.version < 0) const_cast<Plan&>(plan).version = reinterpret_cast<g::SavedStateBase*>(const_cast<char*>(object))->get_Version();
        out += out.back() == '{' ? "\"Version\":" : ",\"Version\":";
        put_whole(out, plan.version);
    }
    out += '}';
}

void put_elements(std::string& out, const Type& t, const char* array, size_t n) {
    out += '[';
    for (size_t i = 0; i < n; i++) {
        if (i) out += ',';
        put(out, *t.element, array + kFirstElement + i * t.step);
    }
    out += ']';
}

void put(std::string& out, const Type& t, const char* at) {
    const auto object = [&] { return *reinterpret_cast<char* const*>(at); };
    switch (t.kind) {
        case Kind::Number: return put_number(out, *reinterpret_cast<const float*>(at));
        case Kind::Whole: return put_whole(out, *reinterpret_cast<const i32*>(at));
        case Kind::Truth: out += *at ? "true" : "false"; return;
        case Kind::Words: return put_words(out, reinterpret_cast<il2::String*>(object()));
        case Kind::Choice: {
            const i32 v = *reinterpret_cast<const i32*>(at);
            for (const auto& [value, name] : t.names)
                if (value == v) {
                    out += '"' + name + '"';
                    return;
                }
            return put_whole(out, v);
        }
        case Kind::Reference: {
            il2::String* id = reinterpret_cast<const g::ExternalReference*>(at)->_refId.get();
            if (id && api.string_length(id) > 0) put_words(out, id);
            else out += "null";
            return;
        }
        case Kind::Numbers:
        case Kind::Wholes:
            for (int i = 0; i < t.count; i++) {
                out += i ? ',' : '[';
                if (t.kind == Kind::Numbers) put_number(out, reinterpret_cast<const float*>(at)[i]);
                else put_whole(out, reinterpret_cast<const i32*>(at)[i]);
            }
            out += ']';
            return;
        // The offsets are those of an object, so of a struct in its box.
        case Kind::Value: return put_members(out, *t.plan, at - sizeof(il2::Object));
        default: break;
    }
    const char* o = object();
    if (!o) {
        out += "null";
        return;
    }
    switch (t.kind) {
        case Kind::Object: {
            // It can be more than what it is declared as.
            const il2::Class* is = reinterpret_cast<const il2::Object*>(o)->klass;
            return put_members(out, is == t.klass ? *t.plan : plan_of(const_cast<il2::Class*>(is)), o);
        }
        case Kind::Array: return put_elements(out, t, o, size_t(reinterpret_cast<const il2::Array<il2::Object*>*>(o)->size()));
        case Kind::List: return put_elements(out, t, *reinterpret_cast<char* const*>(o + t.items), size_t(*reinterpret_cast<const i32*>(o + t.size)));
        case Kind::Thing: {
            auto& thing = *reinterpret_cast<g::CompoundObjectState_ObjectState*>(const_cast<char*>(o));
            out += "{\"ItemDef\":";
            put(out, type_of(il2::class_of<g::ExternalReference>()), reinterpret_cast<const char*>(&thing.ItemDef()));
            out += ",\"Transform\":";
            put(out, type_of(il2::class_of<g::CompoundObjectState_SavedTransform>()), reinterpret_cast<const char*>(&thing.Transform()));
            out += ",\"InstanceSeed\":";
            put_whole(out, thing.InstanceSeed());
            out += ",\"Components\":";
            auto* parts = thing.Components().get();
            static const Type& of = type_of(il2::class_of<g::CompoundObjectState_ComponentState>());
            out += parts ? "[" : "null";
            for (int i = 0; parts && i < parts->size(); i++) {
                if (i) out += ',';
                g::CompoundObjectState_ComponentState* part = (*parts)[i];
                put(out, of, reinterpret_cast<const char*>(&part));
            }
            out += parts ? "]}" : "}";
            return;
        }
        case Kind::Part: {
            auto& part = *reinterpret_cast<g::CompoundObjectState_ComponentState*>(const_cast<char*>(o));
            out += "{\"Id\":";
            put_words(out, part.Id());
            out += ",\"State\":";
            const auto* state = reinterpret_cast<const char*>(part.State().get());
            if (state) put_members(out, plan_of(part.State()->klass), state);
            else out += "null";
            out += '}';
            return;
        }
        default: il2::fail("a kind that cannot be written");
    }
}

// ---- reading

/// Of which class the state of this component is: what the component itself says. Null: there is no such component.
il2::Class* state_class(content::Index def, std::string_view id) {
    static auto& known = *new std::unordered_map<u64, il2::Class*>;
    const u64 key = hash64({reinterpret_cast<const u8*>(id.data()), id.size()}) ^ mix64(def + 1u);
    if (const auto it = known.find(key); it != known.end()) return it->second;
    const content::Prefab prefab(def);
    if (!prefab.ready()) il2::fail("the prefab of definition %u is not loaded", unsigned(def));
    auto* root = il2::get_component<g::SerializableObjectRoot>(prefab.get());
    auto* entries = root ? root->Components().get() : nullptr;
    il2::Class* found = nullptr;
    for (int i = 0; entries && !found && i < entries->size(); i++) {
        g::SerializableObjectRoot_ObjectEntry* e = (*entries)[i];
        if (!e || !il2::alive(e->Target().get()) || il2::to_utf8(e->Id()) != id || !il2::is<g::ISavableState>(e->Target().get())) continue;
        // A round asks what is in it, and in a prefab there is nothing.
        if (il2::is<g::Round>(e->Target().get()) && !COOP_MUT("rounds_are_asked")) found = il2::class_of<g::RoundData_SavedState>();
        else found = api.class_from_system_type(reinterpret_cast<g::ISavableState*>(e->Target().get())->get_SavableStateType());
    }
    return known[key] = found;
}

class Reader {
public:
    explicit Reader(std::string_view text) : at_(text.data()), end_(text.data() + text.size()) {}

    void get(const Type&, char* to);
    bool ended() const { return at_ == end_; }

private:
    [[noreturn]] void wrong(const char* what) const { il2::fail("%s at \"%.*s\"", what, int(std::min<ptrdiff_t>(end_ - at_, 24)), at_); }
    char peek() const { return at_ < end_ ? *at_ : '\0'; }
    bool take(char c) { return peek() == c && (at_++, true); }
    void need(char c) {
        if (!take(c)) wrong(c == '"' ? "no name" : c == ':' ? "no value" : "something else than there should be");
    }
    bool take_word(std::string_view w) { return std::string_view(at_, size_t(end_ - at_)).starts_with(w) && (at_ += w.size(), true); }
    /// What stands in quotes; the escapes are resolved.
    std::string_view words() {
        need('"');
        const char* from = at_;
        while (peek() != '"' && peek() != '\\' && at_ < end_) at_++;
        if (take('"')) return {from, size_t(at_ - 1 - from)};
        words_.assign(from, at_);
        while (!take('"')) {
            if (at_ >= end_) wrong("words without an end");
            if (!take('\\')) {
                words_ += *at_++;
                continue;
            }
            const char c = peek();
            at_++;
            if (c == 'u') {
                if (end_ - at_ < 4) wrong("a letter without an end");
                const u32 code = u32(std::strtoul(std::string(at_, 4).c_str(), nullptr, 16));
                at_ += 4;
                if (code < 0x80) words_ += char(code);
                else if (code < 0x800) words_ += char(0xC0 | code >> 6), words_ += char(0x80 | (code & 0x3F));
                else words_ += char(0xE0 | code >> 12), words_ += char(0x80 | (code >> 6 & 0x3F)), words_ += char(0x80 | (code & 0x3F));
            } else {
                words_ += c == 'n' ? '\n' : c == 'r' ? '\r' : c == 't' ? '\t' : c == 'b' ? '\b' : c == 'f' ? '\f' : c;
            }
        }
        return words_;
    }
    double number() {
        char text[40];
        size_t n = 0;
        while (n < sizeof text - 1 && at_ < end_ && (std::strchr("+-.eE", *at_) || (*at_ >= '0' && *at_ <= '9'))) text[n++] = *at_++;
        text[n] = '\0';
        char* stop = nullptr;
        const double v = std::strtod(text, &stop);
        if (n == 0 || *stop) wrong("no number");
        return v;
    }
    i32 whole() {
        const double v = number();
        if (v != std::floor(v) || std::fabs(v) > 2147483648.0) wrong("no whole number");
        return i32(v);
    }
    void skip() {
        int depth = 0;
        do {
            const char c = peek();
            if (c == '"') words();
            else if (at_ >= end_) wrong("a value without an end");
            else at_++, depth += c == '{' || c == '[' ? 1 : c == '}' || c == ']' ? -1 : 0;
        } while (depth > 0 || (peek() != ',' && peek() != '}' && peek() != ']' && at_ < end_));
    }
    /// How many there are up to the end of this list.
    size_t count() {
        const char* const from = at_;
        size_t n = 0;
        while (peek() != ']') {
            skip();
            n++;
            if (!take(',')) break;
        }
        if (peek() != ']') wrong("a list without an end");
        at_ = from;
        return n;
    }

    /// Calls f(name) with the reader in front of each value.
    template <class F>
    void members(F&& f) {
        need('{');
        while (!take('}')) {
            const std::string name(words());
            need(':');
            f(name);
            if (peek() != '}') need(',');
        }
    }
    void get_members(const Plan& plan, char* object);
    void get_elements(const Type&, char* array, size_t n);
    il2::Object* make(il2::Class*);
    void get_thing(g::CompoundObjectState_ObjectState&);
    void get_part(g::CompoundObjectState_ComponentState&, content::Index def);
    const g::ExternalReference& reference(std::string_view id);

    const char *at_, *end_;
    std::string words_;
    // The same few again and again: thirty rounds of one kind. What these point to is kept by the first place that has it.
    std::vector<std::pair<std::string, g::ExternalReference>> references_;
};

void set(char* to, il2::Object* o) { *reinterpret_cast<il2::Ref<il2::Object>*>(to) = o; }

/// With the constructor: some numbers are not zero in a new one.
il2::Object* Reader::make(il2::Class* k) {
    static auto& known = *new std::unordered_map<il2::Class*, const il2::MethodInfo*>;
    const auto [it, fresh] = known.try_emplace(k, nullptr);
    if (fresh) {
        void* at = nullptr;
        while (const il2::MethodInfo* m = api.class_get_methods(k, &at))
            if (!std::strcmp(api.method_get_name(m), ".ctor") && api.method_get_param_count(m) == 0) it->second = m;
    }
    il2::Object* o = api.object_new(k);
    if (it->second) {
        il2::Exception* error = nullptr;
        api.runtime_invoke(it->second, o, nullptr, &error);
        if (error) il2::fail("a new %s cannot be made", api.class_get_name(k));
    }
    return o;
}

const g::ExternalReference& Reader::reference(std::string_view id) {
    for (const auto& [name, r] : references_)
        if (name == id) return r;
    references_.push_back({std::string(id), g::ExternalReference::Create(id)});
    return references_.back().second;
}

void Reader::get_members(const Plan& plan, char* object) {
    members([&](const std::string& name) {
        for (const Member& m : plan.members)
            if (m.name == name) return get(*m.type, object + m.offset);
        if (plan.has_version && name == "Version") {
            // What another version of the game has written goes through that game's own conversion.
            if (plan.version < 0) const_cast<Plan&>(plan).version = reinterpret_cast<g::SavedStateBase*>(object)->get_Version();
            if (whole() != plan.version && !COOP_MUT("any_version_will_do")) wrong("another version");
            return;
        }
        skip();
    });
}

void Reader::get_elements(const Type& t, char* array, size_t n) {
    for (size_t i = 0; i < n; i++) {
        if (i) need(',');
        get(*t.element, array + kFirstElement + i * t.step);
    }
    need(']');
}

void Reader::get(const Type& t, char* to) {
    switch (t.kind) {
        case Kind::Number: *reinterpret_cast<float*>(to) = float(number()); return;
        case Kind::Whole: *reinterpret_cast<i32*>(to) = whole(); return;
        case Kind::Truth:
            if (take_word("true")) *to = 1;
            else if (take_word("false")) *to = 0;
            else wrong("neither true nor false");
            return;
        case Kind::Choice: {
            if (peek() != '"') {
                *reinterpret_cast<i32*>(to) = whole();
                return;
            }
            const std::string_view name = words();
            for (const auto& [value, known] : t.names)
                if (known == name) {
                    *reinterpret_cast<i32*>(to) = value;
                    return;
                }
            wrong("no such choice");
        }
        case Kind::Numbers:
        case Kind::Wholes:
            for (int i = 0; i < t.count; i++) {
                need(i ? ',' : '[');
                if (t.kind == Kind::Numbers) reinterpret_cast<float*>(to)[i] = float(number());
                else reinterpret_cast<i32*>(to)[i] = whole();
            }
            need(']');
            return;
        case Kind::Value: return get_members(*t.plan, to - sizeof(il2::Object));
        case Kind::Reference:
            if (take_word("null")) *reinterpret_cast<g::ExternalReference*>(to) = {};
            else *reinterpret_cast<g::ExternalReference*>(to) = reference(words());
            return;
        default: break;
    }
    if (take_word("null")) return set(to, nullptr);
    switch (t.kind) {
        case Kind::Words: return set(to, reinterpret_cast<il2::Object*>(il2::new_string(words())));
        // Each is put where it belongs before anything is made for it: the collector looks at nothing of ours but the stack.
        case Kind::Object: {
            il2::Object* o = make(t.klass);
            set(to, o);
            return get_members(*t.plan, reinterpret_cast<char*>(o));
        }
        case Kind::Array: {
            need('[');
            const size_t n = count();
            auto* array = static_cast<char*>(api.array_new(t.element_class, n));
            set(to, reinterpret_cast<il2::Object*>(array));
            return get_elements(t, array, n);
        }
        case Kind::List: {
            need('[');
            const size_t n = count();
            il2::Object* list = make(t.klass);
            set(to, list);
            auto* array = static_cast<char*>(api.array_new(t.element_class, n));
            set(reinterpret_cast<char*>(list) + t.items, reinterpret_cast<il2::Object*>(array));
            *reinterpret_cast<i32*>(reinterpret_cast<char*>(list) + t.size) = i32(n);
            return get_elements(t, array, n);
        }
        case Kind::Thing: {
            auto* thing = reinterpret_cast<g::CompoundObjectState_ObjectState*>(make(t.klass));
            set(to, thing);
            return get_thing(*thing);
        }
        default: il2::fail("a kind that cannot be read");
    }
}

void Reader::get_thing(g::CompoundObjectState_ObjectState& thing) {
    content::Index def = content::kNone;
    members([&](const std::string& name) {
        if (name == "ItemDef") {
            const std::string id(words());
            thing.ItemDef() = reference(id);
            def = content::index_of(id);
            if (def == content::kNone) il2::fail("there is no %s", id.c_str());
        } else if (name == "Transform") {
            get(type_of(il2::class_of<g::CompoundObjectState_SavedTransform>()), reinterpret_cast<char*>(&thing.Transform()));
        } else if (name == "InstanceSeed") {
            thing.InstanceSeed() = whole();
        } else if (name == "Components") {
            if (take_word("null")) return;
            if (def == content::kNone) wrong("components of nothing");
            need('[');
            auto* parts = il2::new_array<g::CompoundObjectState_ComponentState*>(int(count()));
            thing.Components() = parts;
            for (int i = 0; i < parts->size(); i++) {
                if (i) need(',');
                auto* part = reinterpret_cast<g::CompoundObjectState_ComponentState*>(make(il2::class_of<g::CompoundObjectState_ComponentState>()));
                (*parts)[i] = part;
                get_part(*part, def);
            }
            need(']');
        } else {
            skip();
        }
    });
}

void Reader::get_part(g::CompoundObjectState_ComponentState& part, content::Index def) {
    il2::Class* klass = nullptr;
    members([&](const std::string& name) {
        if (name == "Id") {
            const std::string id(words());
            part.Id() = il2::new_string(std::string_view(id));
            klass = state_class(def, id);
        } else if (name == "State" && klass) {
            if (take_word("null")) il2::fail("a component without a state");
            il2::Object* state = make(klass);
            part.State() = reinterpret_cast<g::SavedStateBase*>(state);
            get_members(plan_of(klass), reinterpret_cast<char*>(state));
        } else {
            skip();
        }
    });
}

template <class... T>
void learn() {
    (plan_of(il2::class_of<T>()), ...);
}

}  // namespace

void learn_texts() {
    plan_of(il2::class_of<g::CompoundObjectState>());
    learn<g::AdjustableStock_SavedState, g::AttachmentMount_SavedState, g::BoltActionFirearm_SavedState, g::BreachLoadingFirearm_SavedState,
          g::CHIP_SavedState, g::DustCover_SavedState, g::Flagtachment_SavedState, g::FoldingSight_SavedState, g::FoldingStock_SavedState,
          g::GridStorage_SavedState, g::MagazineCarrierLifter_SavedState, g::MagazineWell_SavedState, g::Magazine_SavedState,
          g::MenuToggleableVisuals_SavedState, g::Pocket_SavedState, g::QDMuzzleInteraction_SavedState, g::ReflexSight_SavedState,
          g::RevolverSpeedloader_SavedState, g::Revolver_SavedState, g::RoundData_SavedState, g::Scope_SavedState, g::SelfLoadingFirearm_SavedState,
          g::StoreBox_SavedStoreBoxState, g::StripperClipSocket_SavedState, g::StripperClip_SavedState, g::TangentSight_SavedState>();
}

void write_text(g::CompoundObjectState* state, std::string& out) {
    out.clear();
    put_members(out, plan_of(il2::class_of<g::CompoundObjectState>()), reinterpret_cast<const char*>(state));
}

g::CompoundObjectState* read_text(std::string_view text) {
    Reader reader(text);
    auto* state = g::CompoundObjectState::New(0);
    il2::Object* there = state;
    reader.get(type_of(il2::class_of<g::CompoundObjectState>()), reinterpret_cast<char*>(&there));
    if (!reader.ended() && !COOP_MUT("goes_on_after_the_end")) il2::fail("the text goes on after its end");
    return reinterpret_cast<g::CompoundObjectState*>(there);
}

}  // namespace coop::items
