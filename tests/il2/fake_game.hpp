// A few classes of an imaginary game, bound by hand in exactly the form the generator writes, and
// their other side in the fake runtime.
#pragma once

#include "fake_runtime.hpp"

namespace game {

struct Damage {  // a value type that is too large for registers and holds a reference
    struct Layout {
        static constexpr il2::Member members[] = {{"amount", 0, "System.Single", nullptr},
                                                  {"source", 8, "Game.Sosig", nullptr},
                                                  {"point", 16, "UnityEngine.Vector3", il2::slot_of<coop::Vec3>()},
                                                  {}};
        IL2_CLASS slot = il2::value_slot(il2::class_slot("Game.dll", "Game", "Damage"), 32, members);
    };
    float amount;
    il2::Ref<struct Sosig> source;
    coop::Vec3 point;
};
static_assert(sizeof(Damage) == 32);

struct IHit : il2::Object {
    IL2_CLASS il2_class = il2::class_slot("Game.dll", "Game", "IHit");
    struct M {
        struct Hit {
            using Signature = int(IHit*, int);
            IL2_METHOD slot = {&IHit::il2_class, "Hit", "System.Int32", "System.Int32", nullptr, il2::kVirtual};
            static constexpr il2::Hookable hookable = il2::Hookable::NoCode;
        };
    };
    int Hit(int strength) {
        void* args[] = {&strength};
        return il2::invoke_as<int>(M::Hit::slot, this, args);
    }
};

struct UnityObject : il2::UnityBase {
    IL2_CLASS il2_class = il2::class_slot("UnityEngine.CoreModule.dll", "UnityEngine", "Object");
};

struct Sosig : UnityObject {
    IL2_CLASS il2_class = il2::class_slot("Game.dll", "Game", "Sosig");
    struct F {
        IL2_FIELD health = {&Sosig::il2_class, "_health", "System.Single", 24, false};
        IL2_FIELD friend_ = {&Sosig::il2_class, "_friend", "Game.Sosig", 32, false};
        IL2_FIELD moved = {&Sosig::il2_class, "_moved", "System.Int32", 44, false};      // elsewhere in this game
        IL2_FIELD retyped = {&Sosig::il2_class, "_retyped", "System.Int32", 48, false};  // a float in this game
        IL2_FIELD count = {&Sosig::il2_class, "count", "System.Int32", 8, true};
        IL2_FIELD gone = {&Sosig::il2_class, "_gone", "System.Int32", 60, false};
    };
    struct M {
        struct Heal {
            using Signature = float(Sosig*, float, bool);
            IL2_METHOD slot = {&Sosig::il2_class, "Heal", "System.Single,System.Boolean", "System.Single", nullptr, 0};
            static constexpr il2::Hookable hookable = il2::Hookable::Yes;
        };
        struct TakeDamage {
            using Signature = void(Sosig*, Damage, int&);
            IL2_METHOD slot = {&Sosig::il2_class, "TakeDamage", "Game.Damage,System.Int32&", "System.Void", il2::slots<Damage>, 0};
            static constexpr il2::Hookable hookable = il2::Hookable::Yes;
        };
        struct Name {
            using Signature = il2::String*(Sosig*, il2::String*);
            IL2_METHOD slot = {&Sosig::il2_class, "Name", "System.String", "System.String", nullptr, 0};
            static constexpr il2::Hookable hookable = il2::Hookable::Yes;
        };
        struct Sound {
            using Signature = int(Sosig*);
            IL2_METHOD slot = {&Sosig::il2_class, "Sound", "", "System.Int32", nullptr, il2::kVirtual};
            static constexpr il2::Hookable hookable = il2::Hookable::Yes;
        };
        struct ctor {
            using Signature = void(Sosig*);
            IL2_METHOD slot = {&Sosig::il2_class, ".ctor", "", "System.Void", nullptr, 0};
        };
        struct Voice {  // the same code as Sound
            using Signature = int(Sosig*);
            IL2_METHOD slot = {&Sosig::il2_class, "Voice", "", "System.Int32", nullptr, 0};
            static constexpr il2::Hookable hookable = il2::Hookable::Yes;
        };
        struct Fail {
            using Signature = void(Sosig*);
            IL2_METHOD slot = {&Sosig::il2_class, "Fail", "", "System.Void", nullptr, 0};
            static constexpr il2::Hookable hookable = il2::Hookable::Yes;
        };
        struct Wound {
            using Signature = il2::Nullable<int>(Sosig*, int);
            IL2_METHOD slot = {&Sosig::il2_class, "Wound", "System.Int32", "System.Nullable<System.Int32>", il2::slots<il2::Nullable<int>>, 0};
            static constexpr il2::Hookable hookable = il2::Hookable::Yes;
        };
        struct TryFriend {
            using Signature = bool(Sosig*, il2::Ref<Sosig>&);
            IL2_METHOD slot = {&Sosig::il2_class, "TryFriend", "Game.Sosig&", "System.Boolean", nullptr, 0};
            static constexpr il2::Hookable hookable = il2::Hookable::Yes;
        };
        struct Peek {  // IntPtr and byte*: both `void*`
            using Signature = void*(void*);
            IL2_METHOD slot = {&Sosig::il2_class, "Peek", "System.IntPtr", "System.IntPtr", nullptr, il2::kStatic};
            static constexpr il2::Hookable hookable = il2::Hookable::Yes;
        };
        struct Skip {
            using Signature = void*(int, void*);
            IL2_METHOD slot = {&Sosig::il2_class, "Skip", "System.Int32,System.Byte*", "System.Byte*", nullptr, il2::kStatic};
            static constexpr il2::Hookable hookable = il2::Hookable::Yes;
        };
        struct Missing {
            using Signature = void(Sosig*, int);
            IL2_METHOD slot = {&Sosig::il2_class, "Heal", "System.Int32", "System.Void", nullptr, 0};
            static constexpr il2::Hookable hookable = il2::Hookable::Yes;
        };
        struct Unhookable {
            using Signature = void(Sosig*);
            IL2_METHOD slot = {&Sosig::il2_class, "Unhookable", "", "System.Void", nullptr, 0};
            static constexpr il2::Hookable hookable = il2::Hookable::Yes;
        };
        struct NeverUsed {
            using Signature = void(Sosig*);
            IL2_METHOD slot = {&Sosig::il2_class, "NeverUsed", "", "System.Void", nullptr, 0};
        };
        struct add_OnHurt {
            using Signature = void(Sosig*, il2::Action<int>*);
            IL2_METHOD slot = {&Sosig::il2_class, "add_OnHurt", "System.Action<System.Int32>", "System.Void", nullptr, 0};
        };
        struct remove_OnHurt {
            using Signature = void(Sosig*, il2::Action<int>*);
            IL2_METHOD slot = {&Sosig::il2_class, "remove_OnHurt", "System.Action<System.Int32>", "System.Void", nullptr, 0};
        };
        struct op_Implicit_1 {
            IL2_METHOD slot = {&Sosig::il2_class, "op_Implicit", "Game.Sosig", "System.String", nullptr, il2::kStatic};
        };
        struct op_Implicit_2 {
            IL2_METHOD slot = {&Sosig::il2_class, "op_Implicit", "Game.Sosig", "System.Single", nullptr, il2::kStatic};
        };
        struct Count {
            using Signature = int(int);
            IL2_METHOD slot = {&Sosig::il2_class, "Count", "System.Int32", "System.Int32", nullptr, il2::kStatic};
            static constexpr il2::Hookable hookable = il2::Hookable::Yes;
        };
    };
    float& _health() { return *reinterpret_cast<float*>(il2::field(F::health, this)); }
    il2::Ref<Sosig>& _friend() { return *reinterpret_cast<il2::Ref<Sosig>*>(il2::field(F::friend_, this)); }
    int& _moved() { return *reinterpret_cast<int*>(il2::field(F::moved, this)); }
    int& _retyped() { return *reinterpret_cast<int*>(il2::field(F::retyped, this)); }
    int& _gone() { return *reinterpret_cast<int*>(il2::field(F::gone, this)); }
    static int& count() { return *reinterpret_cast<int*>(il2::static_field(F::count)); }

    static Sosig* New() {
        il2::Object* made = il2::allocate(il2_class);
        il2::invoke(M::ctor::slot, made, nullptr);
        return reinterpret_cast<Sosig*>(made);
    }
    float Heal(float amount, bool full = false) {
        void* args[] = {&amount, &full};
        return il2::invoke_as<float>(M::Heal::slot, this, args);
    }
    void TakeDamage(Damage damage, int& hits) {
        void* args[] = {&damage, &hits};
        il2::invoke(M::TakeDamage::slot, this, args);
    }
    il2::String* Name(il2::StringArg suffix) {
        void* args[] = {suffix.value};
        return reinterpret_cast<il2::String*>(il2::invoke(M::Name::slot, this, args));
    }
    int Sound() { return il2::invoke_as<int>(M::Sound::slot, this, nullptr); }
    void Fail() { il2::invoke(M::Fail::slot, this, nullptr); }
    il2::Nullable<int> Wound(int index) {
        void* args[] = {&index};
        return il2::invoke_as<il2::Nullable<int>>(M::Wound::slot, this, args);
    }
    bool TryFriend(Sosig*& friend_out) {
        void* args[] = {&friend_out};
        return il2::invoke_as<bool>(M::TryFriend::slot, this, args);
    }
    static void* Peek(void* at) {
        void* args[] = {&at};
        return il2::invoke_as<void*>(M::Peek::slot, nullptr, args);
    }
    static void* Skip(int bytes, void* at) {
        void* args[] = {&bytes, at};
        return il2::invoke_as<void*>(M::Skip::slot, nullptr, args);
    }
    void Missing(int x) {
        void* args[] = {&x};
        il2::invoke(M::Missing::slot, this, args);
    }
    void NeverUsed() { il2::invoke(M::NeverUsed::slot, this, nullptr); }
    void add_OnHurt(il2::Action<int>* value) {
        void* args[] = {value};
        il2::invoke(M::add_OnHurt::slot, this, args);
    }
    void remove_OnHurt(il2::Action<int>* value) {
        void* args[] = {value};
        il2::invoke(M::remove_OnHurt::slot, this, args);
    }
    static il2::String* op_Implicit_to_String(Sosig* s) {
        void* args[] = {s};
        return reinterpret_cast<il2::String*>(il2::invoke(M::op_Implicit_1::slot, nullptr, args));
    }
    static float op_Implicit_to_Single(Sosig* s) {
        void* args[] = {s};
        return il2::invoke_as<float>(M::op_Implicit_2::slot, nullptr, args);
    }
    static int Count(int step) {
        void* args[] = {&step};
        return il2::invoke_as<int>(M::Count::slot, nullptr, args);
    }
};

struct Boss : Sosig {
    IL2_CLASS il2_class = il2::class_slot("Game.dll", "Game", "Boss");
};
struct Rock : il2::Object {
    IL2_CLASS il2_class = il2::class_slot("Game.dll", "Game", "Rock");
};
struct WrongSize {
    struct Layout {
        IL2_CLASS slot = il2::value_slot(il2::class_slot("Game.dll", "Game", "WrongSize"), 8, nullptr);
    };
    double value;
};
struct WrongOffset {
    struct Layout {
        static constexpr il2::Member members[] = {{"a", 0, "System.Int32", nullptr}, {"b", 4, "System.Int32", nullptr}, {}};
        IL2_CLASS slot = il2::value_slot(il2::class_slot("Game.dll", "Game", "WrongOffset"), 12, members);
    };
    int a, b, c;
};
struct WrongType {  // in this game the number is a float
    struct Layout {
        static constexpr il2::Member members[] = {{"number", 0, "System.Int32", nullptr}, {}};
        IL2_CLASS slot = il2::value_slot(il2::class_slot("Game.dll", "Game", "WrongType"), 4, members);
    };
    int number;
};
struct WrongInside {
    struct Layout {
        static constexpr il2::Member members[] = {{"inner", 0, "Game.WrongType", il2::slot_of<WrongType>()}, {}};
        IL2_CLASS slot = il2::value_slot(il2::class_slot("Game.dll", "Game", "WrongInside"), 4, members);
    };
    WrongType inner;
};
struct Larger {  // this game has a field more, in the gap at the end
    struct Layout {
        static constexpr il2::Member members[] = {{"size", 0, "System.Int32", nullptr}, {"on", 4, "System.Boolean", nullptr}, {}};
        IL2_CLASS slot = il2::value_slot(il2::class_slot("Game.dll", "Game", "Larger"), 8, members);
    };
    int size;
    bool on;
};

enum class Mood : int { Calm = 0, Angry = 1, Asleep = 2, Gone = -1 };  // two of them have changed places in this game
enum class Small : int { One = 1 };                                    // this game keeps it in one byte

}  // namespace game

namespace il2 {
IL2_CLASS_OF(game::Mood) = value_slot(class_slot("Game.dll", "Game", "Mood"), 4, nullptr);
IL2_CLASS_OF(game::Small) = value_slot(class_slot("Game.dll", "Game", "Small"), 4, nullptr);
template <>
struct ConstantsOf<game::Mood> {
    static constexpr Constant values[] = {{"Calm", 0}, {"Angry", 1}, {"Asleep", 2}, {"Gone", 18446744073709551615ull}, {}};
    IL2_CONSTANTS slot = {class_slot("Game.dll", "Game", "Mood"), values};
};
}  // namespace il2

namespace game {

/// Holds the structs above in every way a class of the game can.
struct Holder : il2::Object {
    IL2_CLASS il2_class = il2::class_slot("Game.dll", "Game", "Holder");
    static constexpr float kReach = 0.5f;
    struct F {
        IL2_FIELD shape = {&Holder::il2_class, "_shape", "Game.WrongOffset", 16, false, il2::slot_of<WrongOffset>()};
        IL2_FIELD shapes = {&Holder::il2_class, "_shapes", "Game.WrongOffset[]", 32, false, il2::slot_of<WrongOffset>()};
        IL2_FIELD inside = {&Holder::il2_class, "_inside", "Game.WrongInside", 40, false, il2::slot_of<WrongInside>()};
        IL2_FIELD small_ = {&Holder::il2_class, "_small", "Game.Small", 44, false, il2::slot_of<Small>()};
        IL2_FIELD mood = {&Holder::il2_class, "_mood", "Game.Mood", 48, false, il2::slot_of<Mood>()};
        IL2_FIELD larger = {&Holder::il2_class, "_larger", "Game.Larger", 52, false, il2::slot_of<Larger>()};
        IL2_FIELD limit = {&Holder::il2_class, "Limit", "System.Int32", 0, true};  // a constant in this game
    };
    struct M {
        struct Take {
            using Signature = void(Holder*, WrongOffset);
            IL2_METHOD slot = {&Holder::il2_class, "Take", "Game.WrongOffset", "System.Void", il2::slots<WrongOffset>, 0};
        };
    };
    WrongOffset& _shape() { return *reinterpret_cast<WrongOffset*>(il2::field(F::shape, this)); }
    il2::Ref<il2::Array<WrongOffset>>& _shapes() { return *reinterpret_cast<il2::Ref<il2::Array<WrongOffset>>*>(il2::field(F::shapes, this)); }
    WrongInside& _inside() { return *reinterpret_cast<WrongInside*>(il2::field(F::inside, this)); }
    Small& _small() { return *reinterpret_cast<Small*>(il2::field(F::small_, this)); }
    Mood& _mood() { return *reinterpret_cast<Mood*>(il2::field(F::mood, this)); }
    Larger& _larger() { return *reinterpret_cast<Larger*>(il2::field(F::larger, this)); }
    static int& Limit() { return *reinterpret_cast<int*>(il2::static_field(F::limit)); }
    void Take(WrongOffset shape) {
        void* args[] = {&shape};
        il2::invoke(M::Take::slot, this, args);
    }
};

}  // namespace game

namespace il2 {
template <>
struct ConstantsOf<game::Holder> {
    static constexpr Constant values[] = {{"kReach", 1056964608}, {"kName", 0, "holder"}, {"kSame", 7}, {"kGone", 1}, {}};
    IL2_CONSTANTS slot = {class_slot("Game.dll", "Game", "Holder"), values};
};
}  // namespace il2

namespace fake {

/// What the fake game methods saw.
struct Seen {
    int heals = 0, damages = 0, hits = 0;
    float last_amount = 0;
    game::Sosig* last_source = nullptr;
    il2::Object* event = nullptr;  // the delegate in Sosig.OnHurt
};
Seen& seen();

/// MSVC has no attribute that keeps the tables of constants, so something has to refer to them.
extern const il2::ConstantSlot* const kept_tables[];

/// start() and the classes above. Returns nothing; use new_unity(find("Game.Sosig")).
void start_game();

inline game::Sosig* sosig() { return reinterpret_cast<game::Sosig*>(new_unity(find("Game.Sosig"))); }
inline game::Sosig* boss() { return reinterpret_cast<game::Sosig*>(new_unity(find("Game.Boss"))); }

}  // namespace fake
