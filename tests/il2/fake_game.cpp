#include "fake_game.hpp"

namespace fake {

namespace {
Seen g_seen;

float heal(game::Sosig* self, float amount, bool full, const il2::MethodInfo*) {
    g_seen.heals++;
    g_seen.last_amount = amount;
    self->_health() = full ? 100.0f : self->_health() + amount;
    return self->_health();
}
void take_damage(game::Sosig* self, game::Damage damage, int& hits, const il2::MethodInfo*) {
    g_seen.damages++;
    g_seen.last_amount = damage.amount;
    g_seen.last_source = damage.source;
    self->_health() -= damage.amount;
    hits++;
}
il2::String* name(game::Sosig*, il2::String* suffix, const il2::MethodInfo*) { return il2::new_string("sosig" + il2::to_utf8(suffix)); }
int sound(game::Sosig*, const il2::MethodInfo*) { return 1; }
void construct(game::Sosig* self, const il2::MethodInfo*) { self->_health() = 50; }
int boss_sound(game::Sosig*, const il2::MethodInfo*) { return 2; }
void fail_method(game::Sosig*, const il2::MethodInfo*) { throw_managed("System.InvalidOperationException: the sosig is asleep"); }
il2::Nullable<int> wound(game::Sosig*, int index, const il2::MethodInfo*) { return index == 0 ? il2::Nullable<int>() : il2::Nullable<int>(index * 10); }
int count(int step, const il2::MethodInfo*) { return step + 1; }
il2::String* to_text(game::Sosig*, const il2::MethodInfo*) { return nullptr; }
float to_number(game::Sosig*, const il2::MethodInfo*) { return 3; }
bool try_friend(game::Sosig* self, game::Sosig*& friend_out, const il2::MethodInfo*) {
    friend_out = self->_friend();
    return friend_out != nullptr;
}
void* peek(void* at, const il2::MethodInfo*) { return *static_cast<void**>(at); }
char* skip(int bytes, char* at, const il2::MethodInfo*) { return at + bytes; }
int hit(game::Sosig*, int strength, const il2::MethodInfo*) {
    g_seen.hits++;
    return strength * 2;
}
/// A struct that implements IHit: gets the address of its data, not of the box.
int pebble_hit(int* self, int strength, const il2::MethodInfo*) { return *self + strength; }
void unhookable(game::Sosig*, const il2::MethodInfo*) {}
void take(game::Holder*, game::WrongOffset, const il2::MethodInfo*) {}
void add_event(game::Sosig*, il2::Object* d, const il2::MethodInfo*) { g_seen.event = d; }
void remove_event(game::Sosig*, il2::Object* d, const il2::MethodInfo*) {
    if (g_seen.event == d) g_seen.event = nullptr;
}
}  // namespace

Seen& seen() { return g_seen; }

const il2::ConstantSlot* const kept_tables[] = {&il2::ConstantsOf<game::Mood>::slot, &il2::ConstantsOf<game::Holder>::slot};

void start_game() {
    start();
    g_seen = {};
    const char* dll = "Game.dll";
    FakeClass* f32 = find("System.Single");
    FakeClass* i32 = find("System.Int32");
    FakeClass* sosig = add_class(dll, "Game", "Sosig", find("UnityEngine.Object"));
    add_field(sosig, "_health", f32, 24);
    add_field(sosig, "_friend", sosig, 32);
    add_field(sosig, "_moved", i32, 40);
    add_field(sosig, "_retyped", f32, 48);
    add_field(sosig, "count", i32, 8, true);

    FakeClass* damage = add_value(dll, "Game", "Damage", 32);
    damage->fields.clear();
    for (auto [field, type, at] : {std::tuple{"amount", f32, 16}, {"source", sosig, 24}, {"point", find("UnityEngine.Vector3"), 32}}) add_field(damage, field, type, at);
    damage->size = 48;

    FakeClass* ihit = add_class(dll, "Game", "IHit");
    ihit->is_interface = true;
    add_method_raw(ihit, "Hit", type_of(i32), {type_of(i32)}, nullptr, nullptr, 0x440);
    sosig->interfaces.push_back(ihit);

    add_method<float(game::Sosig*, float, bool)>(sosig, "Heal", &heal, "System.Single", {"System.Single", "System.Boolean"});
    add_method<void(game::Sosig*, game::Damage, int&)>(sosig, "TakeDamage", &take_damage, "System.Void", {"Game.Damage", "System.Int32&"});
    add_method<il2::String*(game::Sosig*, il2::String*)>(sosig, "Name", &name, "System.String", {"System.String"});
    add_method<int(game::Sosig*)>(sosig, "Sound", &sound, "System.Int32", {}, 0x40);
    add_method<void(game::Sosig*)>(sosig, ".ctor", &construct, "System.Void", {});
    add_method<int(game::Sosig*)>(sosig, "Voice", &sound, "System.Int32", {});
    add_method<void(game::Sosig*)>(sosig, "Fail", &fail_method, "System.Void", {});
    add_method<int(game::Sosig*, int)>(sosig, "Hit", &hit, "System.Int32", {"System.Int32"}, 0x40);
    add_method<void(game::Sosig*)>(sosig, "Unhookable", &unhookable, "System.Void", {});
    add_method<void(game::Sosig*)>(sosig, "NeverUsed", &unhookable, "System.Void", {});
    add_static<int(int)>(sosig, "Count", &count, "System.Int32", {"System.Int32"});
    add_method<bool(game::Sosig*, game::Sosig*&)>(sosig, "TryFriend", &try_friend, "System.Boolean", {"Game.Sosig&"});
    add_static<void*(void*)>(sosig, "Peek", &peek, "System.IntPtr", {"System.IntPtr"});
    add_static<char*(int, char*)>(sosig, "Skip", &skip, "System.Byte*", {"System.Int32", "System.Byte*"});
    add_static<il2::String*(game::Sosig*)>(sosig, "op_Implicit", &to_text, "System.String", {"Game.Sosig"});
    add_static<float(game::Sosig*)>(sosig, "op_Implicit", &to_number, "System.Single", {"Game.Sosig"});

    FakeClass* nullable = add_value("mscorlib.dll", "System", "Nullable`1", 8);
    FakeClass* maybe = add_closed(nullable, {i32});
    for (auto [k, value] : {std::pair{nullable, find("T")}, {maybe, i32}}) {
        add_field(k, "hasValue", find("System.Boolean"), 16);
        add_field(k, "value", value, 20);
        k->size = 24;
    }
    add_method<il2::Nullable<int>(game::Sosig*, int)>(sosig, "Wound", &wound, "System.Nullable<System.Int32>", {"System.Int32"});

    add_method<void(game::Sosig*, il2::Object*)>(sosig, "add_OnHurt", &add_event, "System.Void", {"System.Action<System.Int32>"});
    add_method<void(game::Sosig*, il2::Object*)>(sosig, "remove_OnHurt", &remove_event, "System.Void", {"System.Action<System.Int32>"});

    FakeClass* boss = add_class(dll, "Game", "Boss", sosig);
    add_method<int(game::Sosig*)>(boss, "Sound", &boss_sound, "System.Int32", {}, 0x40);
    add_class(dll, "Game", "Rock");
    FakeClass* pebble = add_value(dll, "Game", "Pebble", 4);
    pebble->interfaces.push_back(ihit);
    add_method<int(int*, int)>(pebble, "Hit", &pebble_hit, "System.Int32", {"System.Int32"}, 0x40);
    add_value(dll, "Game", "WrongSize", 12);
    FakeClass* wrong = add_value(dll, "Game", "WrongOffset", 12);
    add_field(wrong, "a", i32, 16);
    add_field(wrong, "b", i32, 24);
    wrong->size = 28;
    FakeClass* wrong_type = add_value(dll, "Game", "WrongType", 4);
    add_field(wrong_type, "number", f32, 16);
    wrong_type->size = 20;
    FakeClass* inside = add_value(dll, "Game", "WrongInside", 4);
    add_field(inside, "inner", wrong_type, 16);
    inside->size = 20;
    FakeClass* larger = add_value(dll, "Game", "Larger", 8);
    add_field(larger, "size", i32, 16);
    add_field(larger, "on", find("System.Boolean"), 20);
    add_field(larger, "open", find("System.Boolean"), 21);
    larger->size = 24;

    FakeClass* mood = add_value(dll, "Game", "Mood", 4);
    for (auto [name_, value] : {std::pair{"Calm", 0ull}, {"Asleep", 1ull}, {"Angry", 2ull}, {"Gone", 0xFFFFFFFFull}}) add_constant(mood, name_, mood, value);
    FakeClass* small_ = add_value(dll, "Game", "Small", 1);

    FakeClass* holder = add_class(dll, "Game", "Holder");
    add_field(holder, "_shape", wrong, 16);
    add_field(holder, "_shapes", array_of(wrong), 32);
    add_field(holder, "_inside", inside, 40);
    add_field(holder, "_small", small_, 44);
    add_field(holder, "_mood", mood, 48);
    add_field(holder, "_larger", larger, 52);
    add_constant(holder, "Limit", i32, 5);
    add_constant(holder, "kReach", f32, 0x3E800000);
    add_constant(holder, "kName", find("System.String"), 0, "keeper");
    add_constant(holder, "kSame", i32, 7);
    add_method<void(game::Holder*, game::WrongOffset)>(holder, "Take", &take, "System.Void", {"Game.WrongOffset"});
}

}  // namespace fake
