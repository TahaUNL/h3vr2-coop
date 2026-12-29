# Calling the game from C++

`src/il2` is the way to the game's C# code. The headers in `src/gen`, made from the game by `tools/bindgen`, give every class of the game a C++ type with the same members. Who knows what the game's classes do can write a feature with them; nothing about IL2CPP has to be known. There are no addresses in this repository: everything is found by name when it is first used.

```cpp
#include "gen/Footlong.Damage/DamageSummary.hpp"
#include "gen/Footlong/Player.hpp"
#include "gen/Footlong/Sosig.hpp"
#include "il2/il2.hpp"

static coop::Feature shield{"shield"};

void install() {
    // Nobody dies while an enemy is close.
    il2::Hook<game::Player::M::Died>::before(shield, [](game::Player* self, game::DamageSummary& damage, il2::Flow<void>& flow) {
        for (game::Sosig* s : *il2::find_objects<game::Sosig>()) {
            if (distance(il2::fast::position(s->get_transform()), damage.position) > 5) continue;
            self->_currentHealth() = self->_maxHealth();
            flow.skip();
            return;
        }
    });
}
```

If a name does not exist in this build of the game, or a type is wrong, this does not compile. What goes wrong at run time (null, a destroyed object, a C# exception, a symbol that a newer game no longer has) is an `il2::Error` with the full name in its text. It ends the piece of work it happened in and nothing else.

## 1. Finding things

- `src/gen/INDEX.md`: every C# type, its C++ name and its header. `src/gen/REPORT.md`: the few things that were left out.
- `#include "gen/<assembly>/<Name>.hpp"`. All headers include `gen/fwd.hpp`, which declares every type: pointers to other classes need no further header; calling something on them, or giving them to a helper of `il2`, does ("incomplete type").
- Behind each method stand its C# signature, address, size and **number of callers** in the game. Look in the header first, then find out what the method does.
- Structs have two headers: `<Name>.hpp` is the complete one, `<Name>.layout.hpp` is enough to pass one around.

| C# | C++ |
|---|---|
| `Footlong.Player` | `game::Player` (namespaces are dropped; where that clashes, a longer name: INDEX.md) |
| `Facility.GameState` | `game::Facility_GameState`, also `game::Facility::GameState` |
| `Singleton<Player>` | `game::Singleton_1<game::Player*>`: type arguments as they are stored, classes as pointers |
| `UnityEngine.Object`, `System.Object`, `System.Type` | `game::UnityObject`, `il2::Object`, `il2::SystemType` |
| `int`, `float`, `bool`, `char`, `IntPtr` | `coop::i32`, `float`, `bool`, `char16_t`, `void*` |
| `Vector2/3/4`, `Quaternion`, `Color` | `coop::Vec2/3/4`, `coop::Quat`, `coop::Color` (`base/math.hpp`) |
| `string`, `T[]`, `T[,]`, `List<T>`, `Dictionary<K,V>`, `HashSet<T>` | pointers to `il2::String`, `Array<T>`, `MdArray<T, 2>`, `List<T>`, `Dictionary<K, V>`, `HashSet<T>` |
| `T?`, `(A, B)` | `il2::Nullable<T>`, `il2::ValueTuple<A, B>` |
| `Action<A>`, `Func<A, R>`, `UnityAction<A>` | pointers to `il2::Action<A>`, `il2::Func<A, R>`, `il2::UnityAction<A>` |
| `<I>k__BackingField`, `<>4__this`, `<Spawn>d__39` | `I_backing`, `_4_this`, `Spawn_d39` |
| a name that C++ does not allow (`default`, `min`) | the name with `_` behind it |

In a file of a feature `using namespace game;` is fine; `using namespace il2;` is not, because `Object`, `List` and `Image` exist in both. Inside `namespace coop::...` write `::game::Player`.

## 2. Calling

```cpp
Player* p = Player::I();                             // property get_I. All others: p->get_X(), p->set_X(value)
p->Teleport({0, 1, 0}, {0, 0, 1});                   // structs by value; optional parameters can be left out
GameObject* o = Items::SpawnItem(def, at, Quat{});   // static
AIManager_Team team = AIManager_Team::Hostile;       // flags combine with | & ~; has(value, flags) asks
RaycastHit info;
bool hit = Physics::Raycast(from, to, info, 10);     // ref and out: a C++ variable that the call changes
text->Append("Hot Dogs");                            // string: "text", std::string, il2::String*
def->GetProperty<ItemPCGPropDef*>();                 // generic methods
auto* c = FacilityRun_Config::New();                 // new. Components: il2::add_component<T>(object)
```

- Virtual and interface methods run the method of the object's own class. For `base.Method()`: `il2::invoke_exact(Base::M::Method::slot, self, args)`.
- `this` is checked on every call: `NullObject` when null, `DeadObject` when Unity has destroyed it, `BadCast` when a cast was wrong. Null as an *argument* goes through to C#.
- A C# exception becomes an `Error` of kind `Managed`: type and message in the first line, then the game's own stack.
- A call costs about 400 instructions more than the method itself, and garbage when it returns a number or a struct. Hundreds per frame are fine, thousands are not: section 8.
- Overloads that C++ cannot tell apart have longer names (`ToString_Object`).

**Fields** are functions that return a reference: `p->_currentHealth() = 1;`, static `Pause::_pauseCount() = 0;`, constant `DamageCalculator::DamagePerJoule`. Private ones too. They cost next to nothing. A field that holds an object returns `il2::Ref<T>&`: it reads like a `T*`, and an assignment tells the garbage collector. Never write an object pointer into managed memory in another way (`memcpy`, a cast): the collector then frees the object while the game uses it. Fields of a destroyed Unity object can still be read.

A struct is plain memory. From a field you get the field itself (`c->pose().position.x = 1` changes the object), from a method a copy.

## 3. Objects

```cpp
auto* gun = il2::try_cast<FirearmBase>(item);        // "as". il2::cast throws BadCast; il2::is<T>(o). Interfaces too
auto* list = il2::List<Sosig*>::New();               // Add Insert Remove RemoveAt Clear IndexOf Contains size() [i]
for (Sosig* s : *manager->sosigs()) ...              // arrays, lists, dictionaries, sets; may change inside the loop
for (auto [name, value] : *dictionary) ...           // copies. find(key, otherwise) TryGetValue ContainsKey set Remove
auto* points = il2::new_array<Vec3>(8);              // (*points)[i], size(). T[,]: grid->at(x, y)
il2::Object* boxed = il2::box(5);                    // il2::unbox<int>(boxed)
std::string name = il2::to_utf8(s->get_name());      // the other way: il2::new_string("...")
il2::type_object<Player>();                          // typeof(Player)
```
An index out of range throws. `il2::Object` has `ToString`, `Equals`, `GetHashCode`; `il2::class_name(o)` is for messages.

**Unity helpers** (`il2/unity.hpp`): `get_component<T>`, `get_component_in_children`, `get_component_in_parent`, `get_components<T>(from, il2::kChildren | il2::kInactiveToo)`, `add_component<T>`, `find_objects<T>`, `find_loaded<T>`, `instantiate(prefab, parent)`, `create_scriptable<T>`, `destroy`, `destroy_now`, `name_of`. `from` is a GameObject or any component, `T` a class or an interface. `instantiate` below a destroyed parent throws (C# would put the copy into the scene, awake).

**How long a pointer is good.** Local variables and parameters keep an object alive. Everything else is invisible to the garbage collector: members, statics, `std::vector`, what a stored callable has captured. There use
- `il2::Handle<T>`: keeps the object. `h->Method()`, `T* t = h`, `h.reset()`. Movable, not copyable.
- `il2::WeakHandle<T>`: `get()` is null once the collector has taken it.

A handle does not stop the game from *destroying* a Unity object. Before using one in a later frame ask `il2::alive(o)`, or take `h.live()`, which is null when it is destroyed.

## 4. Hooks

```cpp
using GetLevel = il2::Hook<FacilityRun::M::GetBakedCampaignLevel>;
GetLevel::before(run, [](FacilityRun* self, FacilityRun_StagePointer& stage, il2::Flow<FacilityRun_Level*>& flow) {
    stage.stage = 0;                                 // the original sees the change
    if (replacement) flow.skip(replacement);         // the original does not run
});
il2::HookSwitch s = GetLevel::after(run, [](FacilityRun*, FacilityRun_StagePointer&, FacilityRun_Level*& result, bool ran) { ... });
s.set_on(false);
```

- The descriptor is `Class::M::Method`. Overloads carry their parameter types (`Range_Int32_Int32`, without parameters `_void`), constructors are `ctor`. Parameters: `self` (not for static methods), the arguments by reference, then `Flow<R>&` or `R& result, bool ran`. The last ones can be left out, but `ran` not without the result in front of it, when there is one. A wrong list does not compile, and the message says what is wanted.
- **Behind `ref` and `out` an object is an `il2::Ref<T>&`**, an ordinary argument a `T*&`: `bool TryGetSoundZone(Vector3 at, out SoundZone zone)` is `[](Vec3& at, il2::Ref<SoundZone>& zone, il2::Flow<bool>& flow)`. The game often passes the address of a field, and an assignment there has to tell the garbage collector. The same in delegates with such a parameter.
- Any number of features may hook the same method. Third argument `il2::Order::First / Normal / Last`, then order of registration. `after` also runs when a `before` has skipped the original, but not when the original throws.
- Every callback runs in the guard of its feature. When it throws, its changes to arguments and result are undone, and the others and the original run as if it did not exist. An exception of the game passes through to its C# caller unharmed.
- `GetLevel::original(self, stage)` runs the game's code without callbacks. For `ref` and `out` of an object give it an `il2::Ref<T>` variable; the generated member functions take a `T*` one.
- Hooks stay until the game ends; switch them with the `HookSwitch` or with their feature. Switched off they cost about 25 instructions, a callback about 170. The callable lives as long: it may capture `this` of a feature, never an object of the game.
- **Not every method can be hooked.** The compiler refuses methods that are too short (under 20 bytes: most getters), begin with a call or a loop, share their code with others, or belong to generic classes. Hook a caller, or what the method calls.
- A hook on a virtual method catches the body of that class; an override is a method of its own.
- **Whether a hook helps the compiler cannot know.** A method with **0 callers** in its comment is called by Unity (`Update`, `OnTriggerEnter`), through an interface or a delegate; or it has been copied into its callers, and then a hook on it never runs. The same goes for some callers of a small method that has others. Look at the callers.

## 5. Events and delegates

```cpp
hurt_ = il2::listen(shield, "hurt", player, &Player::add_OnTakeDamage, &Player::remove_OnTakeDamage, [this](DamageSummary d) { ... });
click_ = il2::listen(panel, "click", button->get_onClick(), &UnityEvent::AddListener, &UnityEvent::RemoveListener, [this] { ... });
auto* done = il2::make_delegate<il2::Action<Sosig*>>(shield, "spawned", [](Sosig* s) { ... });
int n = function->Invoke(5);                         // raising one of the game's
```
`listen` returns an `il2::Subscription`: keep it as a member; its end, or `stop()`, takes the callable out again. Static events: the same without the object. A delegate from `make_delegate` lives as long as the game holds it; keep a `Handle` when you need it again. The callable is guarded; when it throws, the game gets a zero. It may stop its own subscription: what it has captured stays until it returns. The text names the work in errors and crash reports: a literal.

## 6. Errors

```cpp
coop::guard(doors, "update", [&] { ... });           // true when it ran to the end
il2::fail("no door %d", id);                         // an error of your own
```
Everything the game calls in the mod runs inside a guard, and so there is one bolt for all of it (`g_bolt`): while it is shut only features made with `always_awake()` run (ARCHITECTURE.md, "Alone"), and `Stir` opens it for one call. Hooks and delegates have their guards; for the frame `src/mod` makes one per feature. A guard catches everything, counts it in the `Feature` (`errors`, and `last_error` with the first line), reports the whole text with the stack to the log, and switches the feature off after `trip_errors` (5) within `trip_seconds` (10): `State::Tripped`; `set_on(true)` starts anew. Do not catch in between. When one object may fail without ending a loop over many, give each its own guard.

| Kind | Meaning |
|---|---|
| `Managed` | the game threw; type, message and stack are in the text |
| `NullObject`, `DeadObject`, `BadCast` | what was called on nothing, on a destroyed object, on something else |
| `MissingSymbol` | this game has no such class, method or field, or in another shape, or with a struct in it that looks different; the text says what it has instead |

`coop::g_running` names the feature and the work that is running now, for the crash journal. Nothing between a hook and the game may be `noexcept`.

## 7. Start and end

`il2::init()` once in `late_load`, on the game's main thread; all calls belong on that thread, others are refused. It logs when the game is another build than the headers. `il2::resolve_all()` afterwards looks up every symbol that the built mod uses and logs what is missing or has moved. It throws nothing and starts no class of the game; `il2::symbols()` has the result as a list.

**Another build of the game** is never read with the layout of this one. Moved fields are used where they are now, methods that have become virtual are dispatched. A method with another signature, a field of another type, a struct with another size or with other fields, an enum of another size: whatever would use it throws `MissingSymbol`, wherever the struct is (parameter, result, field, array, collection), and the log lists it at the start. Two things are only listed, as "different": enumerators and constants with other values, because the compiler has copied them into the mod, and structs with a new field in a gap, which are still read right. Not noticed: fields read through a base class that a class no longer has (method calls are).

After `unload` the mod starts nothing managed by itself any more, but its hooks stay: the game still saves and takes its scene apart through them (MOD.md, section 1). `il2::detach()` and `remove_hooks()` are for programs that end the layer before the runtime, like the tests.

## 8. Fast ways

- `il2/fast.hpp`: the engine's own functions for poses, scale, parent, children, activity, body velocities and time. About 40 instructions, no garbage, `this` is checked. **For everything that happens every frame.** Also what C# has no way to any more: `Collider.excludeLayers`.
- `il2::direct<Sosig::M::get_Dead>(sosig)`: the compiled method with its C signature. No garbage, no virtual dispatch, no checks at all: only for methods you have read, that cannot throw, on an object that is alive. An exception of the game would end in the guard as "foreign exception", without its text.

## 9. Traps

- `X::I()` of a singleton searches the scene when the object is not known yet, and then remembers "none" for good. Before the scene is ready read `X::_instance()`.
- `get_component` and `I()` return null when there is nothing. Calling on that gives a clear error, not a crash, but the rest of that piece of work is lost.
- `std::vector<Sosig*>` across frames: the memory can be somebody else's by then. `Handle`, or an `il2::List` in a `Handle`.
- `ref T Get()` of C# comes as a copy.
- `async` methods and coroutines: the method with the name only starts it. The code is in the class `Outer_Name_d12`, method `MoveNext`; that is where to hook.
- Explicit interface methods (`void ISavableState.SaveState()`) are called `ISavableState_SaveState`, or through a pointer to the interface.
- `'x'` is not a C# char: `u'x'`.
- Objects inside a union (`StructLayout.Explicit`) can only be read.
- The game's platform layer and a few of its members are off limits (CODE-RULES.md). They are not in the headers, hooks on them are refused in the tests and in the lab, and `build.ps1` refuses a library that refers to one of them. All three need the private list of them, `../local/re/off-limits.json`; without it the generator says that nothing is left out.

## 10. Tests

**PC**, `build-host.ps1 -Suite <name>`: keep the decisions of a feature in functions that know nothing of the game and test those. `tests/il2/fake_runtime.*` is a small stand-in for the runtime, `fake_game.*` a few classes in it. `tests/il2/mutants.ps1` proves that the tests of this layer can fail.

**Lab**, `lab/run.ps1 -Suite <name> [-Filter <part of a name>]`: glue against the game's own compiled C#, in an emulated headset process. The program that does this and its suites are private and not in the public repository. A suite is a folder:

```
lab/items/suite.txt       engine                     the lab's Unity and the game's content; most features want it
                          src/game/items             sources, as in tests/<suite>/suite.txt
                          -src/mod/start_android.cpp   (leave this one out when you name src/mod)
lab/items/guest_tests.cpp tests like those for the PC, but running inside
lab/items/host.cpp        only when needed: answers of engine functions, tests from outside
```
```cpp
#include "gen/Footlong/MagazineWell.hpp"
#include "guest.hpp"
TEST(PistolComesWithoutAMagazine) {
    game::GameObject* pistol = lab::spawn("M1911A1", {0, 1, 0});        // Items.SpawnItem of the real item
    auto* well = il2::get_component_in_children<game::MagazineWell>(pistol, true);
    REQUIRE(well != nullptr);
    CHECK(well->_currentMagazine() == nullptr);
}
```
- `lab/guest.hpp` has `spawn`, `item`, `prefab`, `manager`, `frames(n)` (Start, Update, coroutines, LateUpdate), `collect`, `script_errors`, `bare<T>()` and `CHECK_ERROR`. A script of the game that throws fails the test, unless the test takes the errors out with `script_errors()`.
- What stops a test comes with registers and a stack with names. "unknown engine function X" means that the lab's Unity lacks it: define it in the suite's `host.cpp` with `bench.rt.icall("UnityEngine.X::Y_Injected", [](...) { ... })`.
- Physics finds nothing until `host.cpp` sets `bench.engine.physics_query`. Nothing is drawn or heard. What is imitated and how closely: `../local/re/lab/STATUS.md` and `include/lab/engine.h` there. The suites use a copy of the lab, because it still grows; `lab/run.ps1 -NewLab` takes over its present state once that passes `il2` and `unity`. What a suite prints lies in `build/lab/<suite>/said.txt` while it runs, and is shown when it has ended.
- `lab/unity` is the example to copy, `lab/il2` shows everything in this manual at work, and `lab/mod` starts the finished library, looks up everything it uses and lists hooks that were refused: run it before you hand in glue. `lab/other_build` starts it in a game with changed structs, enums and names.
- `lab/run.ps1 -Suite il2 -Everything` (about five minutes) looks up every generated class, method and field in the real runtime with all structs, enumerators and constants, and hooks every method that may be hooked and compares it with the original.

## 11. Working on the layer

`build.ps1` and `build-host.ps1` run the generator when it or the game has changed. By hand: `python tools/bindgen` (compares every method, field offset and struct size with the dump), `--compile 40` (compiles every header), `--compile 1 --match "^gen/Footlong/"` (each alone).

| Files | |
|---|---|
| `api` | the exported C functions of the runtime |
| `object`, `collections` | what managed objects look like in C++ |
| `bind`, `runtime` | slots (one per symbol, found by name at first use), calls, handles, casts |
| `symbols` | the slots of the finished library, collected by the linker, and what is different in the running game |
| `hook`, `hook_arm64` | the callbacks; redirecting machine code (And64InlineHook, corrected copy in `third_party`) |
| `tools/bindgen` | `metadata` reads the game, `model` chooses types and names, `machine` judges code, `emit` writes, `verify` compares; `off_limits` knows what is left out |

What the layer relies on in this runtime (metadata 39, Unity 6000.3), checked at start or in the lab: the collector is incremental and needs the write barrier; GC handles are pointers; `runtime_invoke` neither checks `this` nor dispatches, and returns values in boxes, a full `T?` as a plain T, raw pointers as they are; delegates are raised with a jump to `invoke_impl(method_code, arguments..., method)`, so that nothing holds them during the call; only the exception's own `ToString` knows its stack; `object_new` returns null when a static constructor fails; engine functions take `m_CachedPtr` and return GC handles.
