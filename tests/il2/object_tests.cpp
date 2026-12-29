// Calls, fields, casts, handles, strings and what goes wrong with them.
#include <thread>

#include "base/log.hpp"
#include "fake_game.hpp"
#include "testing.hpp"

using namespace fake;
using game::Sosig;
using Kind = il2::Error::Kind;

namespace {

/// Runs `fn`, which must throw an Error of this kind whose text contains `part`.
template <class F>
void expect_error(Kind kind, const char* part, F&& fn, int line) {
    try {
        fn();
    } catch (const il2::Error& e) {
        if (e.kind != kind || e.text.find(part) == std::string::npos)
            testing::report_failure(__FILE__, line, "expected error", testing::format("[%s] %s", il2::to_string(e.kind), e.what()));
        return;
    }
    testing::report_failure(__FILE__, line, "expected error", std::string("nothing thrown; wanted: ") + part);
}
#define CHECK_ERROR(kind, part, ...) expect_error(kind, part, [&] { __VA_ARGS__; }, __LINE__)

}  // namespace

namespace {
struct OnceNotVirtual {
    IL2_METHOD slot = {&Sosig::il2_class, "Sound", "", "System.Int32", nullptr, 0};
};
}  // namespace

TEST(CallPassesValuesAndReturnsThem) {
    start_game();
    Sosig* s = sosig();
    s->_health() = 10;
    CHECK_EQ(s->Heal(2.5f), 12.5f);
    CHECK_EQ(seen().last_amount, 2.5f);
    CHECK_EQ(s->Heal(0, true), 100.0f);
    CHECK_EQ(Sosig::Count(4), 5);
}

TEST(CallPassesStructsByValueAndRefParametersByReference) {
    start_game();
    Sosig *s = sosig(), *other = sosig();
    s->_health() = 50;
    game::Damage d{20, other, {1, 2, 3}};
    int hits = 6;
    s->TakeDamage(d, hits);
    CHECK_EQ(hits, 7);
    CHECK_EQ(s->_health(), 30.0f);
    CHECK(seen().last_source == other);
}

TEST(CallDispatchesVirtualMethodsOnTheObject) {
    start_game();
    CHECK_EQ(sosig()->Sound(), 1);
    CHECK_EQ(boss()->Sound(), 2);
    CHECK_EQ(*reinterpret_cast<int*>(il2::invoke_exact(Sosig::M::Sound::slot, boss(), nullptr) + 1), 1);
    // The headers are from a game in which it was not virtual.
    CHECK_EQ(il2::invoke_as<int>(OnceNotVirtual::slot, boss(), nullptr), 2);
}

TEST(CallThroughAnInterfaceReachesClassAndBoxedStruct) {
    start_game();
    CHECK_EQ(il2::cast<game::IHit>(boss())->Hit(21), 42);
    il2::Object* pebble = new_object(find("Game.Pebble"));
    *reinterpret_cast<int*>(pebble + 1) = 100;
    CHECK_EQ(il2::cast<game::IHit>(pebble)->Hit(5), 105);
}

TEST(NullableResultsKeepTheirEmptiness) {
    start_game();
    Sosig* s = sosig();
    CHECK(!s->Wound(0));
    CHECK_EQ(*s->Wound(3), 30);
    CHECK_THROWS((void)*s->Wound(0), il2::Error);
}

TEST(ErrorsNameTheMember) {
    start_game();
    Sosig* none = nullptr;
    CHECK_ERROR(Kind::NullObject, "Game.Sosig.Heal(Single, Boolean): called on null", none->Heal(1));
    CHECK_ERROR(Kind::NullObject, "Game.Sosig._health: read on null", none->_health() = 1);
    CHECK_ERROR(Kind::Managed, "Game.Sosig.Fail(): System.InvalidOperationException: the sosig is asleep\n  at Fake.Method (System.Int32 x)\n  at Fake.Caller ()", sosig()->Fail());
    CHECK_ERROR(Kind::MissingSymbol, "Game.Sosig.Heal(Int32): this game has Heal(Single, Boolean)", sosig()->Missing(1));
    CHECK_ERROR(Kind::MissingSymbol, "Game.Sosig._gone: no field of that name", sosig()->_gone());
    CHECK_ERROR(Kind::MissingSymbol, "Game.Sosig._retyped: is a System.Single in this game, a System.Int32 in the mod", sosig()->_retyped());
}

TEST(ExceptionsThatCannotDescribeThemselvesKeepTheirMessage) {
    start_game();
    static std::string message;
    find("Game.Sosig")->methods.front()->code = reinterpret_cast<void*>(+[](Sosig*, float, bool, const il2::MethodInfo*) -> float {
        throw_managed(message, "System.SilentException");
    });
    for (const size_t length : {5u, 1022u, 1023u, 5000u}) {
        message = std::string(length, 'x');
        try {
            sosig()->Heal(1);
            CHECK(false);
        } catch (const il2::Error& e) {
            const std::string start = "Game.Sosig.Heal(Single, Boolean): ";
            CHECK_EQ(e.text.size(), start.size() + std::min<size_t>(length, 1023));
            CHECK(e.text.find_first_not_of('x', start.size()) == std::string::npos);
        }
    }
}

TEST(DestroyedObjectsRefuseCallsButKeepTheirFields) {
    start_game();
    Sosig* s = sosig();
    s->_health() = 7;
    CHECK(il2::alive(s));
    kill(s);
    CHECK(!il2::alive(s));
    CHECK_ERROR(Kind::DeadObject, "Game.Sosig.Heal(Single, Boolean): this Game.Sosig has been destroyed", s->Heal(1));
    CHECK_ERROR(Kind::DeadObject, "Game.IHit.Hit(Int32): this Game.Sosig has been destroyed", il2::cast<game::IHit>(s)->Hit(1));
    CHECK_EQ(s->_health(), 7.0f);
    CHECK(!il2::alive(static_cast<Sosig*>(nullptr)));
    CHECK(il2::alive(new_object(find("Game.Rock"))));
    CHECK(!il2::alive(static_cast<il2::Object*>(s)));
}

TEST(ConstructorsRunBeforeTheEngineKnowsTheObject) {
    start_game();
    Sosig* s = Sosig::New();
    CHECK_EQ(s->_health(), 50.0f);
    CHECK(!il2::alive(s));  // nobody has given it an engine side here
}

TEST(CallOnAnObjectOfAnotherClassIsRefused) {
    start_game();
    auto* rock = reinterpret_cast<Sosig*>(new_object(find("Game.Rock")));
    CHECK_ERROR(Kind::BadCast, "Game.Sosig.Heal(Single, Boolean): called on a Game.Rock", rock->Heal(1));
}

TEST(CastsFollowTheClassHierarchyAndInterfaces) {
    start_game();
    il2::Object *b = boss(), *s = sosig(), *rock = new_object(find("Game.Rock"));
    CHECK(il2::is<Sosig>(b) && il2::is<game::Boss>(b) && il2::is<game::IHit>(b));
    CHECK(!il2::is<game::Boss>(s) && !il2::is<Sosig>(rock) && !il2::is<Sosig>(nullptr));
    CHECK(il2::try_cast<Sosig>(rock) == nullptr);
    CHECK(il2::cast<Sosig>(static_cast<il2::Object*>(nullptr)) == nullptr);
    CHECK_ERROR(Kind::BadCast, "a Game.Sosig is not a Game.Boss", il2::cast<game::Boss>(s));
}

TEST(FieldsUseTheOffsetsOfTheRunningGame) {
    start_game();
    Sosig* s = sosig();
    s->_moved() = 99;
    CHECK_EQ(*reinterpret_cast<int*>(reinterpret_cast<char*>(s) + 40), 99);
    CHECK(Sosig::F::moved.state == il2::State::Moved);
    Sosig::count() = 5;
    CHECK_EQ(*reinterpret_cast<int*>(find("Game.Sosig")->statics + 8), 5);
    CHECK_EQ(find("Game.Sosig")->inits, 1);
}

TEST(LookingSymbolsUpStartsNoClass) {
    start_game();
    coop::log::set_sink([](coop::log::Level, const char*) {});
    il2::resolve_all();
    coop::log::set_sink(nullptr);
    CHECK_EQ(find("Game.Sosig")->inits, 0);
    CHECK(Sosig::F::count.state == il2::State::Ok);
    Sosig::count() = 5;
    Sosig::count() = 6;
    CHECK_EQ(find("Game.Sosig")->inits, 1);
}

TEST(ConversionsAreChosenByTheirResult) {
    start_game();
    CHECK_EQ(Sosig::op_Implicit_to_String(sosig()), nullptr);
    CHECK_EQ(Sosig::op_Implicit_to_Single(sosig()), 3.0f);
}

TEST(EveryReferenceWriteTellsTheCollector) {
    start_game();
    Sosig *s = sosig(), *other = sosig();
    int before = world().barriers;
    s->_friend() = other;
    CHECK_EQ(world().barriers, before + 1);
    CHECK(s->_friend() == other && s->_friend()->_friend() == nullptr);
    game::Damage d{1, other, {}};
    before = world().barriers;
    game::Damage in_the_heap = {};
    in_the_heap = d;  // as in `object->last_damage() = d`
    CHECK_EQ(world().barriers, before + 1);
    s->_friend() = nullptr;
    CHECK(!s->_friend());
}

TEST(StructsWithAnotherLayoutAreRefused) {
    start_game();
    CHECK_ERROR(Kind::MissingSymbol, "Game.WrongSize: is 12 bytes in this game, 8 in the mod", il2::class_of<game::WrongSize>());
    CHECK_ERROR(Kind::MissingSymbol, "Game.WrongOffset: has its field b at 8 in this game, at 4 in the mod", il2::class_of<game::WrongOffset>());
}

TEST(FieldsAndMethodsWithAnotherStructAreRefused) {
    start_game();
    auto* h = reinterpret_cast<game::Holder*>(new_object(find("Game.Holder")));
    const char* offset = "Game.WrongOffset: has its field b at 8 in this game, at 4 in the mod";
    CHECK_ERROR(Kind::MissingSymbol, "Game.Holder._shape: Game.WrongOffset: has its field b at 8 in this game, at 4 in the mod", h->_shape().b = 7);
    CHECK_ERROR(Kind::MissingSymbol, offset, h->_shapes() = nullptr);
    CHECK_ERROR(Kind::MissingSymbol, "Game.Holder.Take(WrongOffset): Game.WrongOffset: has its field b", h->Take({}));
    CHECK_ERROR(Kind::MissingSymbol, "Game.Holder._inside: Game.WrongInside: Game.WrongType: its field number is a System.Single in this game, a System.Int32 in the mod",
                h->_inside().inner.number = 7);
    CHECK_ERROR(Kind::MissingSymbol, "Game.Holder._small: Game.Small: is 1 bytes in this game, 4 in the mod", h->_small() = game::Small::One);
    CHECK_ERROR(Kind::MissingSymbol, "Game.Holder.Limit: is a constant in this game", h->Limit() = 6);
    h->_mood() = game::Mood::Angry;  // other values are no other shape
    h->_larger().on = true;
    CHECK(h->_larger().size == 0);

    // An array that comes from somewhere else than a field.
    auto* raw = reinterpret_cast<il2::Class*>(find("Game.WrongOffset"));
    auto* shapes = static_cast<il2::Array<game::WrongOffset>*>(il2::api.array_new(raw, 2));
    CHECK_EQ(shapes->size(), 2);
    CHECK_ERROR(Kind::MissingSymbol, offset, (*shapes)[1].b = 7);
    CHECK_ERROR(Kind::MissingSymbol, offset, for (game::WrongOffset& s : *shapes) s.b = 7);
}

TEST(CopiesDoNotGoBelowADestroyedParent) {
    start_game();
    Sosig *original = sosig(), *parent = sosig();
    kill(parent);
    CHECK_ERROR(Kind::DeadObject, "instantiate below a destroyed Game.Sosig", il2::instantiate(original, reinterpret_cast<game::Transform*>(parent)));
}

TEST(HandlesHoldAndRelease) {
    start_game();
    Sosig* s = sosig();
    {
        il2::Handle<Sosig> a = s, b;
        CHECK_EQ(world().handles.size(), size_t(1));
        b = std::move(a);
        CHECK(!a && b == s && b->_health() == 0);
        CHECK_EQ(world().handles.size(), size_t(1));
        b = sosig();
        CHECK_EQ(world().handles.size(), size_t(1));
        CHECK(b.live() == b.get());
        kill(b);
        CHECK(b.get() != nullptr && b.live() == nullptr);
    }
    CHECK_EQ(world().handles.size(), size_t(0));
    il2::WeakHandle<Sosig> weak(s);
    CHECK(weak.get() == s);
    collect(s);
    CHECK(weak.get() == nullptr);
}

TEST(AfterDetachNothingManagedIsTouched) {
    start_game();
    Sosig* s = sosig();
    il2::Handle<Sosig> h = s;
    il2::detach();
    CHECK_ERROR(Kind::Other, "not available", s->Heal(1));
    h.reset();
    CHECK_EQ(world().handles.size(), size_t(1));  // left to the dying process
}

TEST(OtherThreadsAreRefused) {
    start_game();
    Sosig* s = sosig();
    std::string text;
    std::thread([&] {
        try {
            s->Heal(1);
        } catch (const il2::Error& e) {
            text = e.text;
        }
    }).join();
    CHECK_EQ(text, std::string("called from another thread than the game's main thread"));
    CHECK_EQ(seen().heals, 0);
}

TEST(StringsSurviveTheTrip) {
    start_game();
    for (const char* text : {"", "plain", "Gül \xF0\x9F\x8C\xAD Hot-Dog", "\xE2\x82\xAC 5"}) CHECK_EQ(il2::to_utf8(il2::new_string(text)), std::string(text));
    CHECK_EQ(il2::to_utf8(il2::new_string("bad \xFF byte, cut \xE2\x82")), std::string("bad \xEF\xBF\xBD byte, cut \xEF\xBF\xBD"));
    CHECK_EQ(il2::to_utf8(nullptr), std::string());
    CHECK_EQ(il2::to_utf8(sosig()->Name(" 1")), std::string("sosig 1"));
    CHECK_EQ(il2::to_utf8(sosig()->Name(nullptr)), std::string("sosig"));
    CHECK_EQ(il2::to_utf8(boss()->ToString()), std::string("Game.Boss"));
}

TEST(BoxesKnowTheirType) {
    start_game();
    il2::Object* b = il2::box(41);
    CHECK_EQ(il2::unbox<int>(b), 41);
    CHECK_ERROR(Kind::BadCast, "a System.Int32 is not a System.Single", il2::unbox<float>(b));
}

TEST(DirectCallsReachTheCodeAndInitialiseTheClass) {
    start_game();
    Sosig* s = sosig();
    CHECK_EQ(il2::direct<Sosig::M::Heal>(s, 3.0f, false), 3.0f);
    CHECK_EQ(find("Game.Sosig")->inits, 0);
    CHECK_EQ(il2::direct<Sosig::M::Count>(1), 2);
    CHECK_EQ(find("Game.Sosig")->inits, 1);
}

TEST(ArraysCheckTheirBounds) {
    start_game();
    il2::Array<Sosig*>* a = il2::new_array<Sosig*>(3);
    Sosig* s = sosig();
    const int before = world().barriers;
    (*a)[2] = s;
    CHECK_EQ(world().barriers, before + 1);
    int n = 0;
    for (Sosig* x : *a) n += x == s;
    CHECK_EQ(n, 1);
    CHECK_ERROR(Kind::Other, "index 3 is outside the array of 3", (*a)[3] = s);
    CHECK_ERROR(Kind::Other, "index -1", (*a)[-1] = s);
    il2::Array<Sosig*>* none = nullptr;
    CHECK_ERROR(Kind::NullObject, "the array is null", none->size());
    il2::Array<int>* numbers = il2::new_array<int>(2);
    (*numbers)[1] = 7;
    CHECK_EQ(numbers->data()[1], 7);
}

TEST(SymbolsAreThoseTheProgramUses) {
    start_game();
    bool heal = false, never = false, sosig_class = false, field = false;
    for (const il2::Symbol& s : il2::symbols()) {
        heal |= s.name == "Game.Sosig.Heal(Single, Boolean)" && s.kind == il2::Symbol::Kind::Method;
        never |= s.name.find("NeverUsed") != std::string::npos;
        sosig_class |= s.name == "Game.Sosig" && s.kind == il2::Symbol::Kind::Class;
        field |= s.name == "Game.Sosig._health" && s.kind == il2::Symbol::Kind::Field;
    }
    CHECK(heal && sosig_class && field);
    CHECK_MSG(!never, "a method that nothing calls is in the list");
}

TEST(ResolveAllReportsAndNeverThrows) {
    start_game();
    static int warnings;
    static std::string all;
    warnings = 0;
    all.clear();
    coop::log::set_sink([](coop::log::Level level, const char* line) {
        warnings += level == coop::log::Level::Warn;
        all += std::string(line) + "\n";
    });
    const il2::Resolved r = il2::resolve_all();
    coop::log::set_sink(nullptr);
    const auto said = [](const std::string& line) { CHECK_MSG(all.find(line) != std::string::npos, "not in the log: %s\n%s", line.c_str(), all.c_str()); };
    CHECK(r.classes > 5 && r.methods > 10 && r.fields > 5);
    CHECK_EQ(r.moved, 1);
    CHECK_EQ(warnings, r.missing + 1 + 3);
    said("missing: Game.Sosig.Heal(Int32): this game has Heal(Single, Boolean)");
    said("moved: Game.Sosig._moved is at 40 in this game, was at 44");
    said("missing: Game.WrongOffset: has its field b at 8 in this game, at 4 in the mod");
    said("missing: Game.Holder._shape: Game.WrongOffset: has its field b at 8 in this game, at 4 in the mod");
    said("missing: Game.Holder._shapes: Game.WrongOffset: has");
    // What has another value cannot be refused.
    CHECK_EQ(r.different, 1 + 2 + 3);
    said("different: Game.Larger: in this game it also has open\n");
    said("different: Game.Mood: in this game Angry is 2 (mod: 1), Asleep is 1 (mod: 2)\n");
    said("different: Game.Holder: in this game kReach is 0.25 (mod: 0.5), kName is \"keeper\" (mod: \"holder\"), kGone is gone\n");
    CHECK_EQ(r.constants, 4 + 4);
    said(testing::format("and 8 constants: %d missing, 1 moved, 6 different", r.missing));
    CHECK_EQ(sosig()->Heal(1), 1.0f);
}

TEST(ManyDifferencesFillSeveralLines) {
    start_game();
    static std::vector<std::string> lines;
    lines.clear();
    FakeClass* mood = find("Game.Mood");
    std::vector<il2::Constant> values;
    static std::vector<std::string> names;
    names.clear();
    for (int i = 0; i < 100; i++) names.push_back("Mood_number_" + std::to_string(i));
    for (int i = 0; i < 100; i++) {
        add_constant(mood, names[size_t(i)].c_str(), mood, coop::u64(i + 1));
        values.push_back({names[size_t(i)].c_str(), coop::u64(i)});
    }
    values.push_back({});
    const il2::Constant* const before = std::exchange(il2::ConstantsOf<game::Mood>::slot.values, values.data());
    coop::log::set_sink([](coop::log::Level, const char* line) {
        if (std::string(line).starts_with("il2: different: Game.Mood: ")) lines.push_back(line);
    });
    il2::resolve_all();
    coop::log::set_sink(nullptr);
    il2::ConstantsOf<game::Mood>::slot.values = before;
    CHECK(lines.size() > 4);
    std::string all;
    for (const std::string& l : lines) {
        CHECK(l.size() < 1000);
        all += l + ", ";
    }
    for (int i = 0; i < 100; i++) CHECK(all.find(names[size_t(i)] + " is " + std::to_string(i + 1) + " (mod: " + std::to_string(i) + "),") != std::string::npos);
}
