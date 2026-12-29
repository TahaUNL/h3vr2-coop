// The feature as the mod sees it: gives the core the game's side, and tells it when a level stands.
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"

#include "game/world/glue/common.hpp"
#include "game/world/glue/hands.hpp"
#include "game/world/glue/hooks.hpp"
#include "game/world/glue/security.hpp"
#include "game/world/glue/supplies.hpp"
#include "game/world/glue/survey.hpp"
#include "game/world/glue/targets.hpp"
#include "game/world/glue/things.hpp"
#include "game/world/glue/vending.hpp"

#include "game/world/world.hpp"

#include <cstdio>
#include <unordered_map>
#include <utility>

#include "game/items/items.hpp"
#include "game/local_player.hpp"
#include "game/scene/scene.hpp"
#include "game/schema.hpp"
#include "mod/module.hpp"
#include "mod/session.hpp"

namespace coop::world {

namespace app = mod::app;

namespace {

constexpr double kPatience = 3;  // seconds for fuses and coils that do not come

class GamePort final : public Port {
public:
    explicit GamePort(glue::Parts& parts) : things(parts), hands(parts, things), siren(parts), gates(parts, things), supplies(parts, things), vending(parts, things) {}

    // The objects of a scene die together. This one tells when.
    bool standing() override { return il2::alive(anchor_.get()); }
    void stands() { anchor_ = ::game::GameObject::New("coop level"); }
    void forget() {
        if (standing()) il2::destroy(anchor_.get());
        anchor_.reset();
        vending.forget();
        hands.clear();
        gates.clear();
        siren.forget();
        supplies.clear();
        things.clear();
    }
    Vec3 head() override { return local::player().eyes.p; }

    bool read(int thing, Values& out) override { return things.read(thing, out); }
    Applied apply(int thing, int which, u64 value, const How& how) override {
        const glue::Thing* t = things.get(thing);
        return t && t->cls == Class::VendingMachine ? vending.open(thing, int(value)) : things.apply(thing, which, value, how);
    }
    void hold_still(int thing, bool still) override { things.hold_still(thing, still); }

    bool held(int thing) override { return hands.held(thing); }
    float where(int thing) override { return hands.where(thing); }
    void drive(int thing, float where) override { hands.drive(thing, where); }
    void release(int thing) override { hands.release(thing); }
    void open_hand(int thing) override { hands.open_hand(thing); }
    u8 latches(int crate) override { return hands.latches(crate); }
    void open_latches(int crate, u8 latches, bool instantly) override { hands.open_latches(crate, latches, instantly); }

    CrateInfo crate(int thing) override { return hands.crate(thing); }
    void build(int crate, const CrateInfo& info) override { hands.build(crate, info); }
    bool built(int crate) override { return hands.built(crate); }
    void remove(int crate) override { hands.remove(crate); }
    void put_out_loot(int crate) override { hands.put_out_loot(crate); }

    Alarm alarm() override { return siren.alarm(); }
    void alert(bool has_position, Vec3 position) override { siren.alert(has_position, position); }
    void show_alarm(bool has_position, Vec3 position) override { siren.show(has_position, position); }
    void set_alarm_left(float seconds) override { siren.set_left(seconds); }
    void end_alarm() override { siren.end(); }
    bool note_alarm() override { return siren.note(); }

    Doors doors(int airlock) override { return gates.doors(airlock); }
    bool inside(int airlock) override { return gates.inside(airlock); }
    bool cleaning(int airlock) override { return gates.cleaning(airlock); }
    void clean(int airlock) override { gates.clean(airlock); }
    void show_cleaning(int airlock) override { gates.show_cleaning(airlock); }
    void wait(int airlock, float seconds) override { gates.wait(airlock, seconds); }

    bool stock(int machine, Stock& out) override { return supplies.read(machine, out); }
    void set_stock(int machine, const Units& units) override { supplies.set(machine, units); }

    Apps apps(int machine) override { return vending.apps(machine); }
    bool machine(int machine, Machine& out) override { return vending.look(machine, out); }
    double game_time() override { return il2::fast::time(); }

    bool not_uploaded(std::span<const u16> items, std::vector<u16>& out) override { return vending.not_uploaded(items, out); }
    bool offered(std::vector<u16>& out) override { return vending.offered(out); }
    bool press_upload() override { return vending.press_upload(); }
    bool write_down(std::span<const u16> items) override { return vending.write_down(items); }
    void tell_upload(int how_many, rep::PeerId by) override { vending.tell_upload(how_many, by); }

    void scanned(std::string_view ref_id) override { hooks->scanned(ref_id); }

    glue::Things things;
    glue::Hands hands;
    glue::Siren siren;
    glue::Gates gates;
    glue::Supplies supplies;
    glue::VendingMachines vending;
    glue::Hooks* hooks = nullptr;

private:
    il2::Handle<::game::GameObject> anchor_;
};

class WorldModule;
WorldModule* g_module = nullptr;

class WorldModule final : public mod::Module {
public:
    WorldModule() : Module("world", {game::kProp, game::kCrate, game::kRun}, {game::kPropose, game::kAlarmAsk, game::kScanned, game::kStockUse, game::kUploaded}) {
        port_.hooks = &hooks_;
        g_module = this;
    }
    ~WorldModule() override { g_module = nullptr; }

    std::vector<rep::KindRules> rules() const override { return {kPropRules, kCrateRules}; }

    // ---- life
    void install() override {
        hooks_.install();
        targets_.install();
    }
    void session_started() override { core_.session_started(app::registry()); }
    void session_ended() override {
        core_.session_ended(mod::session::in_a_game());
        port_.vending.session_ended();
        port_.siren.guest(false);
        hooks_.forget();
    }
    void world_opened() override { core_.world_opened(); }
    void scene_ready() override {
        parts_.start_anew();
        awaited_ = true;
        waiting_since_ = -1;
    }
    void scene_leaving() override {
        // The scene still stands, only this feature stops or sleeps: what has been broken or used up in it nobody could find a second time.
        left_ = {};
        if (port_.standing() && !COOP_MUT("looks_at_the_level_anew")) left_ = {visit_, core_.survey(), port_.things.remember(core_.survey().things.size())};
        core_.level_goes();
        port_.siren.guest(false);
        targets_.forget();
        hooks_.forget();
        port_.forget();
        numbers_.clear();
        awaited_ = false;
        named_ = 0;
    }

    /// He can open his game in the middle of a level that he has begun without the mod. What was broken, used up or pulled out by then
    /// leaves nothing behind that anybody could find: so how it was at the beginning is looked at while it is still so.
    bool watch(const mod::Frame& frame) override {
        if (COOP_MUT("nobody_has_looked_at_the_level")) return true;
        if (!scene::built()) return false;
        const u32 visit = scene::current().visit;
        if (left_.visit == visit && !left_.survey.things.empty()) return true;  // from before it fell asleep
        if (std::exchange(watched_, visit) != visit) waiting_since_ = -1;
        if (!has_come(frame.now)) return false;
        const scene::Kind kind = scene::current().kind;
        glue::run(parts_.things, "see how the level begins", [&] {
            glue::Things things(parts_);
            Survey survey = glue::look_around(things, kind == scene::Kind::Facility, kind == scene::Kind::Hub);
            left_ = {visit, survey, things.remember(survey.things.size())};
            if (COOP_MUT("watching_changes_something")) port_.stands();
        });
        COOP_INFO("world: seen asleep, %d things", int(left_.survey.things.size()));
        return true;
    }

    // ---- frame
    void update(const mod::Frame& frame) override {
        parts_.look();
        if (awaited_) look_at_the_level(frame.now);
        port_.siren.guest(app::is_client() && scene::blocks_spawns());
        port_.gates.update();
        hooks_.update(frame.now);
        port_.vending.update(frame.now, core_.shared(), [this](int machine) { core_.woken(machine); });
        core_.update(moment(frame));
        if (app::role() != app::Role::None) port_.vending.tell_whose_they_are(core_);
        if (core_.visit() && core_.visit() != named_) {
            named_ = core_.visit();
            COOP_INFO("world: this level is shared from now on");
            hooks_.take_away_what_is_used_up();
            name();
            targets_.look_around();
        }
        targets_.update();
    }
    void late(const mod::Frame& frame) override { core_.late(moment(frame)); }

    // ---- registry
    void spawned(rep::Entity& e) override { core_.spawned(e); }
    void despawned(rep::Entity& e) override { core_.despawned(e); }
    void owner_changed(rep::Entity& e, rep::PeerId, Bytes) override { core_.owner_changed(e); }
    void state_changed(rep::Entity& e, rep::FieldId field) override { core_.state_changed(e, field); }
    void streamed(rep::Entity& e, rep::FieldId field) override { core_.streamed(e, field); }
    void event(rep::Entity*, rep::EventKind kind, Bytes bytes, rep::PeerId from, double) override { core_.event(kind, bytes, from); }
    bool approve(rep::PeerId who, std::span<rep::Entity* const> entities, Bytes) override { return core_.approve(who, entities); }
    void refused(std::span<rep::Entity* const> entities, Bytes) override { core_.refused(entities); }
    void resynced() override { core_.resynced(); }
    void peer_left(rep::PeerId p) override { core_.peer_left(p); }
    void peer_silent(rep::PeerId p, bool silent) override {
        COOP_INFO("world: %s player %d", silent ? "nothing is heard of" : "something is heard again of", int(p));
        core_.peer_silent(p, silent);
    }

    void numbers(std::string& line) override {
        static const char* const levels[] = {"not compared", "the same as the host's", "set right", "ANOTHER ONE"};
        const Props::Counters& c = core_.props().counters();
        char text[240];
        std::snprintf(text, sizeof text, "%d things, level %s, %u wishes (%u refused), %u decided, %u done for others, %u given up, %u without an answer", core_.props().size(),
                      levels[size_t(core_.level())], c.wishes, c.wishes_refused, c.handled, c.applied, c.gave_up, c.impatient);
        line = text;
        if (const Units* u = core_.stocks().vending()) {
            std::snprintf(text, sizeof text, ", in stock %d meat, %d metal, %d mustard", u->meat, u->metal, u->mustard);
            line += text;
        }
        parts_.each([&](glue::Part& p) {
            if (!p.feature.on()) line += std::string(", without ") + p.title;
        });
    }

    // ---- questions of the others
    int number_of(::game::GameObject* part) {
        if (!il2::alive(part)) return -1;
        for (::game::Transform* t = part->get_transform(); t; t = il2::fast::parent(t))
            if (const auto it = numbers_.find(il2::native(t)); it != numbers_.end()) return it->second;
        return -1;
    }
    Prop prop(int thing) {
        const glue::Thing* t = port_.things.get(thing);
        if (!t) return {};
        return {core_.key_of(thing), t->cls, il2::alive(t->it.get()) ? t->it.get() : nullptr, core_.entity_of(thing)};
    }
    World& core() { return core_; }

private:
    World::Moment moment(const mod::Frame& f) const {
        const rep::WorldId here = app::role() == app::Role::None ? rep::WorldId(0) : scene::world_here();
        return {f.now, f.dt, f.black, scene::built() && here != 0 && here == app::registry().world(), !scene::loading()};
    }

    void look_at_the_level(double now) {
        if (!scene::built()) return;
        visit_ = scene::current().visit;
        if (left_.visit == visit_ && !left_.survey.things.empty()) return go_on();
        left_ = {};
        if (!has_come(now)) return;
        const bool facility = scene::current().kind == scene::Kind::Facility, hub = scene::current().kind == scene::Kind::Hub;
        awaited_ = false;
        // Whatever goes wrong in here, the level has to stand at the end: everybody waits for it in the dark. It then has
        // no shared things.
        Survey survey;
        const bool found = glue::run(parts_.things, "find the things of the level", [&] {
            survey = glue::look_around(port_.things, facility, hub);
            note_numbers();
        });
        if (!found) {
            survey = {};
            port_.things.clear();
            numbers_.clear();
        }
        glue::run(parts_.things, "begin with a level", [&] { port_.stands(); });
        COOP_INFO("world: %d things in %d places", int(survey.things.size()), int(survey.roots.size()));
        begin(std::move(survey), hub, facility && found, false);
        name();
    }
    /// The fuses and coils that the scene makes some frames later. After a while: also without them.
    bool has_come(double now) {
        if (waiting_since_ < 0) waiting_since_ = now;
        bool come = true;  // also when it cannot be found out
        glue::run(parts_.things, "wait for fuses and coils", [&] { come = glue::everything_has_come(); });
        if (!come && now - waiting_since_ < kPatience) return false;
        if (!come) COOP_WARN("world: a fuse or a coil of this level has not come. It will have no name, and each player has his own");
        return true;
    }
    /// The same level as before this feature was switched off, or as it was seen asleep, with everything in it that has been destroyed since.
    void go_on() {
        Left left = std::exchange(left_, {});
        awaited_ = false;
        glue::run(parts_.things, "find the things of the level again", [&] {
            port_.things.take_up(left.things);
            note_numbers();
            port_.stands();
            // Asleep nothing has a name.
            for (glue::Thing& t : port_.things.all())
                if (t.key && il2::alive(t.item.get()) && !items::find_keyed(t.key)) t.key = 0;
        });
        COOP_INFO("world: back in the same level, with %d things", int(left.survey.things.size()));
        const scene::Kind kind = scene::current().kind;
        begin(std::move(left.survey), kind == scene::Kind::Hub, kind == scene::Kind::Facility, true);
        if (app::role() == app::Role::None) name();  // else as soon as it is known whose names count
    }
    void begin(Survey survey, bool hub, bool generated, bool again) {
        port_.hands.scene_stands();
        port_.gates.scene_stands();
        port_.vending.scene_stands();
        core_.level_stands(std::move(survey), hub, generated, again);
    }
    void note_numbers() {
        for (size_t i = 0; i < port_.things.all().size(); i++) {
            // What hangs on a vending machine and is no thing of its own is none for the others either.
            if (port_.things.all()[i].cls == Class::VendingMachine) continue;
            if (::game::Component* it = port_.things.all()[i].it; il2::alive(it)) numbers_.emplace(il2::native(it->get_transform()), int(i));
        }
    }
    /// Fuses, coils and chips are items with a name that hangs on their place.
    void name() {
        glue::run(parts_.things, "name what sits in the level", [&] {
            if (const int n = glue::name_items(port_.things, core_.keys())) COOP_INFO("world: %d fuses, coils and chips have got their names", n);
        });
    }

    glue::Parts parts_;
    GamePort port_{parts_};
    World core_{port_};
    glue::Hooks hooks_{core_, parts_, port_.gates, port_.vending};
    glue::Targets targets_{core_, parts_, port_.things};
    std::unordered_map<const void*, int> numbers_;  // the engine's transform → thing, for as long as the scene stands
    bool awaited_ = false;  // a scene is there, and nobody has looked at it yet
    double waiting_since_ = -1;
    u32 watched_ = 0;  // the visit that is looked at asleep
    u32 named_ = 0;  // the visit whose names the items have
    u32 visit_ = 0;  // of the scene that was looked at
    struct Left {
        u32 visit = 0;  // another scene stands when this is not the current one
        Survey survey;
        std::vector<glue::Remembered> things;
    } left_;  // when this feature was switched off, or as it was seen asleep
};

/// Null: this feature is not there, or it was switched off.
WorldModule* module() { return g_module && g_module->feature.on() ? g_module : nullptr; }

}  // namespace

std::unique_ptr<mod::Module> make_module() { return std::make_unique<WorldModule>(); }

// Without this feature nobody waits for it, and everything is as the game has made it.
bool ready() { return !module() || module()->core().ready(); }
Level level() { return module() ? module()->core().level() : Level::Same; }
Level level_of(rep::PeerId p) { return module() ? module()->core().level_of(p) : Level::Unknown; }
bool level_ready() { return !module() || module()->core().level_ready(); }

Prop prop_of(::game::GameObject* part) { return module() ? module()->prop(module()->number_of(part)) : Prop{}; }
Prop find(Key key) { return module() ? module()->prop(module()->core().thing_of(key)) : Prop{}; }
Prop find(rep::EntityId id) { return module() ? module()->prop(module()->core().thing_of(id)) : Prop{}; }
rep::EntityId entity_for(Key key) { return module() ? module()->core().entity_for(key) : rep::kNoEntity; }
bool propose(Key key, u64 value, int which) { return module() && module()->core().propose(key, value, which); }
bool past_airlock() { return module() && module()->core().past_airlock(); }
bool is_furniture(::game::GameObject* root) { return glue::furniture(root); }

}  // namespace coop::world
