#include "il2/symbols.hpp"

#include <algorithm>
#include <bit>
#include <cstdio>
#include <cstring>

#include "base/log.hpp"
#include "il2/runtime.hpp"

#if defined(_MSC_VER) && !defined(__clang__)
#pragma section("il2c$a", read, write)
#pragma section("il2c$z", read, write)
#pragma section("il2m$a", read, write)
#pragma section("il2m$z", read, write)
#pragma section("il2f$a", read, write)
#pragma section("il2f$z", read, write)
#pragma section("il2v$a", read, write)
#pragma section("il2v$z", read, write)
namespace {
__declspec(allocate("il2c$a")) coop::u64 first_class = 0;
__declspec(allocate("il2c$z")) coop::u64 last_class = 0;
__declspec(allocate("il2m$a")) coop::u64 first_method = 0;
__declspec(allocate("il2m$z")) coop::u64 last_method = 0;
__declspec(allocate("il2f$a")) coop::u64 first_field = 0;
__declspec(allocate("il2f$z")) coop::u64 last_field = 0;
__declspec(allocate("il2v$a")) coop::u64 first_constants = 0;
__declspec(allocate("il2v$z")) coop::u64 last_constants = 0;
}  // namespace
#define IL2_BEGIN(section, marker) (&marker + 1)
#define IL2_END(section, marker) (&marker)
#else
#define IL2_BOUNDARY(name) extern "C" __attribute__((weak, visibility("hidden"))) coop::u64 name[]
IL2_BOUNDARY(__start_il2_classes);
IL2_BOUNDARY(__stop_il2_classes);
IL2_BOUNDARY(__start_il2_methods);
IL2_BOUNDARY(__stop_il2_methods);
IL2_BOUNDARY(__start_il2_fields);
IL2_BOUNDARY(__stop_il2_fields);
IL2_BOUNDARY(__start_il2_constants);
IL2_BOUNDARY(__stop_il2_constants);
#define IL2_BEGIN(section, marker) __start_##section
#define IL2_END(section, marker) __stop_##section
#endif

namespace il2 {

namespace {

/// tools/bindgen/off_limits.py goes through them in the finished library, and counts on these sizes.
static_assert(sizeof(ClassSlot) == 64 && sizeof(MethodSlot) == 88 && sizeof(FieldSlot) == 56 && sizeof(ConstantSlot) == 72);

/// The linker may leave gaps of zeros between the slots; the first word of a slot is never zero.
template <class Slot, class F>
void walk(const u64* at, const u64* end, F&& fn) {
    static_assert(sizeof(Slot) % 8 == 0 && alignof(Slot) == 8);
    while (at < end) {
        if (*at == 0) {
            at++;
            continue;
        }
        fn(*reinterpret_cast<const Slot*>(at));
        at += sizeof(Slot) / 8;
    }
}

template <class C, class M, class F>
void walk_all(C&& on_class, M&& on_method, F&& on_field) {
    walk<ClassSlot>(IL2_BEGIN(il2_classes, first_class), IL2_END(il2_classes, last_class), on_class);
    walk<MethodSlot>(IL2_BEGIN(il2_methods, first_method), IL2_END(il2_methods, last_method), on_method);
    walk<FieldSlot>(IL2_BEGIN(il2_fields, first_field), IL2_END(il2_fields, last_field), on_field);
}

template <class F>
void walk_constants(F&& on_constants) {
    walk<ConstantSlot>(IL2_BEGIN(il2_constants, first_constants), IL2_END(il2_constants, last_constants), on_constants);
}

std::string where_moved(const FieldSlot& s) {
    return "is at " + std::to_string(s.offset) + " in this game, was at " + std::to_string(s.dumped);
}

/// Fields that a struct has got in a gap between the others, so that it is still read right. But one that the mod makes
/// itself has nothing sensible there.
std::string unknown_fields(const ClassSlot& s) {
    std::string names;
    void* iter = nullptr;
    while (FieldInfo* f = s.members && s.klass ? api.class_get_fields(s.klass, &iter) : nullptr) {
        if (api.field_get_flags(f) & detail::kStaticMember) continue;
        const Member* m = s.members;
        while (m->name && std::strcmp(m->name, api.field_get_name(f)) != 0) m++;
        if (!m->name) names += (names.empty() ? "" : ", ") + std::string(api.field_get_name(f));
    }
    return names;
}

std::string in_words(const std::string& type, u64 bits, int size) {
    if (type == "System.Single" || type == "System.Double") {
        char text[40];
        std::snprintf(text, sizeof text, "%.9g", size == 4 ? double(std::bit_cast<float>(u32(bits))) : std::bit_cast<double>(bits));
        return text;
    }
    const int above = 64 - 8 * size;
    return std::to_string(i64(bits << above) >> above);
}

/// What is wrong with a constant: "Kill is 1 (mod: 0)". Empty when nothing is.
std::string difference(Class* owner, const Constant& c) {
    FieldInfo* field = detail::field_named(owner, c.name);
    if (field == nullptr || !(api.field_get_flags(field) & detail::kLiteral)) return std::string(c.name) + " is gone";
    const std::string type = detail::type_name(api.field_get_type(field));
    if ((type == "System.String") != (c.text != nullptr)) return std::string(c.name) + " is a " + type;
    if (c.text != nullptr) {
        String* now = nullptr;
        api.field_static_get_value(field, &now);
        const std::string text = to_utf8(now);
        return text == c.text ? "" : std::string(c.name) + " is \"" + text + "\" (mod: \"" + c.text + "\")";
    }
    const int size = std::clamp(api.class_value_size(api.class_from_il2cpp_type(api.field_get_type(field)), nullptr), 1, 8);
    u64 now = 0;
    api.field_static_get_value(field, &now);
    if (std::memcmp(&now, &c.bits, size_t(size)) == 0) return "";
    return std::string(c.name) + " is " + in_words(type, now, size) + " (mod: " + in_words(type, c.bits, size) + ")";
}

}  // namespace

std::vector<Symbol> symbols() {
    std::vector<Symbol> all;
    walk_all([&](const ClassSlot& s) { all.push_back({Symbol::Kind::Class, s.state, describe(s), ""}); },
             [&](const MethodSlot& s) { all.push_back({Symbol::Kind::Method, s.state, describe(s), ""}); },
             [&](const FieldSlot& s) {
                 all.push_back({Symbol::Kind::Field, s.state, describe(s), s.state == State::Moved ? where_moved(s) : ""});
             });
    return all;
}

Resolved resolve_all() {
    Resolved r;
    const auto say_different = [](const ClassSlot& s, const std::string& what) {
        COOP_WARN("il2: different: %s: in this game %s", describe(s).c_str(), what.c_str());
    };
    auto attempt = [&](const auto& slot, int& count) {
        count++;
        try {
            resolve(slot);
        } catch (const std::exception& e) {
            r.missing++;
            COOP_WARN("il2: missing: %s", e.what());
        }
    };
    walk_all(
        [&](const ClassSlot& s) {
            attempt(s, r.classes);
            const std::string more = unknown_fields(s);
            if (more.empty() || COOP_MUT("new_fields_not_told")) return;
            r.different++;
            say_different(s, "it also has " + more);
        },
        [&](const MethodSlot& s) { attempt(s, r.methods); },
        [&](const FieldSlot& s) {
            attempt(s, r.fields);
            if (s.state != State::Moved) return;
            r.moved++;
            COOP_INFO("il2: moved: %s %s", describe(s).c_str(), where_moved(s).c_str());
        });
    walk_constants([&](const ConstantSlot& s) {
        if (COOP_MUT("constants_not_compared")) return;
        try {
            resolve(s.owner);
        } catch (const std::exception&) {
            return;  // whatever uses the class itself has said so above
        }
        std::string line;
        for (const Constant* c = s.values; c->name; c++) {
            r.constants++;
            const std::string text = difference(s.owner.klass, *c);
            if (text.empty()) continue;
            r.different++;
            if (line.size() > 600) {  // a new member in the middle of an enum moves all that follow
                say_different(s.owner, line);
                line.clear();
            }
            line += (line.empty() ? "" : ", ") + text;
        }
        if (!line.empty()) say_different(s.owner, line);
    });
    const int all = r.classes + r.methods + r.fields;
    if (r.missing) COOP_WARN("il2: %d of %d symbols are missing in this game", r.missing, all);
    COOP_INFO("il2: %d symbols in use (%d classes, %d methods, %d fields) and %d constants: %d missing, %d moved, %d different", all, r.classes,
              r.methods, r.fields, r.constants, r.missing, r.moved, r.different);
    return r;
}

void detail::forget_all() {
    walk_all(
        [](const ClassSlot& s) {
            s.klass = nullptr;
            s.state = State::Unresolved;
        },
        [](const MethodSlot& s) {
            s.method = nullptr;
            s.seen = nullptr;
            s.direct_ready = false;
            s.state = State::Unresolved;
        },
        [](const FieldSlot& s) {
            s.offset = -1;
            s.address = nullptr;
            s.state = State::Unresolved;
        });
    walk_constants([](const ConstantSlot& s) { s.owner.klass = nullptr; });
}

}  // namespace il2
