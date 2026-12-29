// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong/SerializableObjectRoot.hpp"
#include "gen/UnityEngine.CoreModule/Component.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.PhysicsModule/Collider.hpp"
#include "il2/il2.hpp"

#include "game/items/glue/module.hpp"

#include <cmath>
#include <utility>

#include "base/log.hpp"
#include "base/mutation.hpp"
#include "game/applying.hpp"
#include "game/enemies/enemies.hpp"
#include "game/items/glue/pictures.hpp"
#include "game/items/glue/pockets.hpp"
#include "game/items/glue/sizes.hpp"
#include "game/items/items.hpp"
#include "game/scene/scene.hpp"
#include "game/schema.hpp"
#include "game/world/world.hpp"
#include "mod/session.hpp"
#include "rep/replicator.hpp"

namespace coop::items {

namespace app = mod::app;

namespace {
ItemsModule* g_module = nullptr;
}  // namespace

ItemsModule::ItemsModule() : Module("items", {game::kItem}, Core::kEvents) { g_module = this; }
ItemsModule::~ItemsModule() { g_module = nullptr; }

std::vector<rep::KindRules> ItemsModule::rules() const { return {Core::rules()}; }

// ---- life

void ItemsModule::session_started() {
    stands_ = 0;
    core.session_started(app::registry(), scene::world_here() == 0);
}

/// This feature was switched off for a while, or the registry was replaced.
void ItemsModule::resynced() {
    core.resynced();
    // They say it only when it changes.
    if (app::is_host() && !COOP_MUT("nobody_asks_the_enemies")) enemies::tell_belongings_again();
}

void ItemsModule::session_ended() {
    stands_ = 0;
    // At its end the session says already what comes next. Else only this feature was switched off, and the others play on.
    using mod::session::State;
    const State now = mod::session::state();
    const bool goes_on = (now == State::Hosting || now == State::Connected || now == State::Leaving) && !COOP_MUT("a_feature_is_a_session");
    // What is my player's is his when this feature comes back, also when a friend has made it, a merchant has worn it or the scene
    // has put it out. The rest is what it was: unsold, on show, or a guest's copy of what the host has.
    if (goes_on && !COOP_MUT("taken_things_are_the_scenes"))
        clean("keep what my player has taken", [&] {
            const bool guest = app::registry().self() != rep::kHost;
            port.things.each([&](Body& b) {
                if (core.taken(b.number)) b.birth = {b.number, b.def, Origin::Play, guest ? u64(0) : b.birth.key, 0}, b.settled = true;
            });
        });
    clean("give the things back", [&] { core.session_ended(!goes_on); });
    clean("give back what lies loose", [&] { loose.give_back(); });
    clean("hide the pockets of the others", [&] { port.holding.hide_pockets(); });
    clean("finish what stands on rails", [&] { port.rails.finish(); });
    clean("bury what is gone", [&] { port.rails.bury(true); });
    clean("forget what was asked for", [&] { hooks.forget(); });
}

void ItemsModule::world_opened() {
    stands_ = 0;
    step("leave the old world", [&] { core.world_opened(); });
    step("finish what stands on rails", [&] { port.rails.finish(); });
}

void ItemsModule::scene_ready() { hooks.look_around(); }

/// Everything of the old scene is gone or goes in a moment. Whatever fails here, nothing may keep a hold on it.
void ItemsModule::scene_leaving() {
    stands_ = 0;
    clean("forget the items", [&] { core.scene_leaving(); });
    clean("forget what lies loose", [&] { loose.give_back(); });
    clean("forget what is held", [&] { port.holding.clear(); });
    clean("forget what hangs on my player", [&] { on_me.clear(); });
    clean("bury what is gone", [&] { port.rails.bury(true); });  // what was in a holster is not in the scene that goes
    clean("forget what stands on rails", [&] { port.rails.clear(); });
    clean("forget what is being built", [&] { port.scribe.clear(); });
    clean("forget the things", [&] { port.things.start_anew(); });
    clean("forget what is awaited", [&] { hooks.leave_scene(); });
}

/// The prefabs that this feature keeps from one scene to the next go. And the names, which are for others: without them the game rolls its
/// dice with the number that it has drawn itself, and writes that into the save. And the table: nobody hears any more when this scene goes, and
/// what is bought, taken or thrown away meanwhile. look_around() makes it anew.
bool ItemsModule::rest() {
    give_the_lender_back();
    forget_unread_sizes();
    port.things.each([](Body& body) {
        if (body.drew && !COOP_MUT("the_numbers_stay")) body.root->_instanceSeed() = *body.drew;
    });
    if (!COOP_MUT("the_table_stays")) port.things.forget_all();
    return true;
}

// ---- frame

/// The scene of the open world stands, and the fuses and coils in it have their names.
void ItemsModule::look_at_the_scene() {
    if (app::role() == app::Role::None || stands_ != 0 || !scene::built()) return;
    const rep::WorldId here = COOP_MUT("any_scene_will_do") ? app::registry().world() : scene::world_here();
    if (here == 0 || here != app::registry().world() || (app::works("world") && !world::ready())) return;
    stands_ = here;
    core.scene_built();
    guard(port.singles, "let players pass what lies loose", [&] { loose.let_players_pass(); });
}

/// Before the scene is finished here everything in it is looked at anyway.
void ItemsModule::put_there(::game::GameObject* root) {
    if (stands_ != 0) guard(port.singles, "let players pass what has come later", [&] { loose.let_players_pass(root); });
}

// One part that fails costs what it does itself, not the frame of all the others: a thing that is not shown for a moment
// is better than hands that nobody looks at.
void ItemsModule::update(const mod::Frame& frame) {
    step("begin a frame", [&] { hooks.frame(frame.now); });
    step("look at the scene", [&] { look_at_the_scene(); });
    step("do what others did", [&] { core.update(frame.now); });
    step("finish what stands on rails", [&] { port.rails.finish(); });
    step("plan the work", [&] { start_work(); });
    // Not in a frame in which something is made.
    if (!mod::work::pending(job_)) step("bury what is gone", [&] { port.rails.bury(frame.black); });
    if (warm_ || !frame.black || app::role() == app::Role::None) return;
    warm_ = true;
    guard(port.singles, "warm up", [&] { port.scribe.warm_up(); });
}

void ItemsModule::start_work() {
    const float urgency = core.urgency();
    if (urgency == -std::numeric_limits<float>::infinity()) return;
    if (mod::work::pending(job_)) return mod::work::set_urgency(job_, urgency);
    job_ = mod::work::add(feature, "make a thing", urgency, [this] {
        const bool more = core.work();
        port.rails.finish();
        return !more;
    });
}

void ItemsModule::late(const mod::Frame& frame) {
    step("finish new things", [&] { port.scribe.late(); });
    step("finish what is held", [&] { port.holding.late(); });
    step("tell what my player did", [&] { core.late(frame.now, frame.black); });
    step("show the pockets of the others", [&] { port.holding.show_pockets(frame.dt); });
    step("finish what stands on rails", [&] { port.rails.finish(); });
    step("forget what is gone", [&] { port.things.sweep(); });
}

// ---- for the others

bool ItemsModule::identify(::game::Collider* collider, mod::Identity& out) {
    if (app::role() == app::Role::None || !il2::alive(collider)) return false;
    const Thing thing = port.things.of(collider);
    const rep::EntityId id = thing ? core.entity_of(thing) : rep::kNoEntity;
    rep::Entity* entity = id != rep::kNoEntity ? app::registry().find(id) : nullptr;
    if (!entity) return false;
    out = {entity, 0, core.mine(thing)};
    return true;
}

void ItemsModule::numbers(std::string& line) {
    core.numbers(line);
    line += ", " + std::to_string(port.things.size()) + " in the table, ";
    port.scribe.numbers(line);
    port.holding.numbers(line);
    port.rails.numbers(line);
    hooks.numbers(line);
    if (port.singles.errors > 0) line += ", errors " + std::to_string(port.singles.errors);
}

namespace {

/// Null when the feature is switched off or not there.
ItemsModule* module() { return g_module && g_module->feature.on() ? g_module : nullptr; }
/// The same, and null without a session too.
ItemsModule* playing() { return app::role() != app::Role::None ? module() : nullptr; }

::game::GameObject* object_of_thing(ItemsModule& m, Thing thing) {
    Body* body = m.port.things.find(thing);
    return body ? body->object.get() : nullptr;
}

/// Asks the core about the item that this is a part of. What the mod has just taken out of the world does nothing any
/// more, although it stands there until the end of the frame: no. It is the same in the frame in which this feature goes off.
template <class Object, class F>
bool may(Object* object, F&& ask) {
    if (!g_module) return true;
    Things& things = g_module->port.things;
    const Thing thing = things.size() > 0 ? things.of(object) : 0;
    if (ItemsModule* m = playing()) return (!thing || things.find(thing) || COOP_MUT("the_going_still_act")) && ask(m->core, thing);
    const Body* body = things.find_going(thing);
    return !body || !body->going || COOP_MUT("nothing_goes_when_it_is_off");
}

}  // namespace

// ---- items.hpp

std::unique_ptr<mod::Module> make_module() { return std::make_unique<ItemsModule>(); }

rep::EntityId entity_of(::game::GameObject* object) {
    ItemsModule* m = playing();
    return m ? m->core.entity_of(m->port.things.of(object)) : rep::kNoEntity;
}
rep::EntityId entity_of(::game::Component* part) {
    ItemsModule* m = playing();
    return m ? m->core.entity_of(m->port.things.of(part)) : rep::kNoEntity;
}

bool is_item(::game::GameObject* object) {
    ItemsModule* m = module();
    return m && m->port.things.of(object) != 0;
}

bool mine(::game::GameObject* object) {
    return may(object, [](Core& core, Thing t) { return core.mine(t); });
}
bool mine(::game::Component* part) {
    return may(part, [](Core& core, Thing t) { return core.mine(t); });
}
bool secure(::game::GameObject* object) {
    return may(object, [](Core& core, Thing t) { return core.secure(t); });
}
bool wake(::game::GameObject* object) {
    return may(object, [](Core& core, Thing t) { return core.wake(t); });
}

/// Also in the frame in which this feature has gone off: what burns goes on burning.
rep::PeerId thrown_by(::game::GameObject* grenade) {
    const Thing thing = g_module ? g_module->port.things.of(grenade) : 0;
    const rep::PeerId who = thing ? g_module->port.scribe.thrown_by(thing) : rep::kNoPeer;
    return who != rep::kNoPeer ? who : app::self();
}

rep::PeerId last_in_hand(rep::EntityId id) {
    ItemsModule* m = playing();
    return m ? m->core.last_in_hand(id) : rep::kNoPeer;
}

void take_first(std::span<::game::GameObject* const> objects, std::function<void(bool ours)> then) {
    ItemsModule* m = playing();
    if (!m) return then(true);
    std::vector<Thing> things;
    for (::game::GameObject* object : objects)
        if (const Thing thing = m->port.things.of(object)) things.push_back(thing);
    m->core.take_first(std::move(things), std::move(then));
}

Standing object_of(rep::EntityId id) {
    ItemsModule* m = playing();
    if (!m) return {};
    const Core::Stand stand = m->core.stand_of(id);
    ::game::GameObject* object = object_of_thing(*m, stand.thing);
    return object ? Standing{stand.as, object} : Standing{};
}

ghost::Ghost* ghost_of(rep::EntityId id) {
    ItemsModule* m = playing();
    auto* picture = m ? static_cast<GamePicture*>(m->core.picture_of(id)) : nullptr;
    return picture ? picture->ghost() : nullptr;
}

InHand in_hand(Hand hand) {
    ItemsModule* m = playing();
    return m ? m->core.in_hand(hand) : InHand{};
}

bool carried_by_me(::game::GameObject* object) {
    ItemsModule* m = module();
    const Thing thing = m ? m->port.things.of(object) : 0;
    return thing && m->core.carried_by_me(thing);
}

std::optional<Pose> in_a_friends_hand(::game::GameObject* object) {
    ItemsModule* m = playing();
    const Thing thing = m ? m->port.things.of(object) : 0;
    return thing ? m->core.in_a_friends_hand(thing) : std::nullopt;
}

void each_seen_on(rep::PeerId who, const std::function<void(const Seen&)>& f) {
    if (ItemsModule* m = module()) m->each_seen_on(who, f);
}

bool settling(::game::GameObject* object) {
    ItemsModule* m = playing();
    return m && m->core.settling(m->port.things.of(object));
}

void drop_everything() {
    if (ItemsModule* m = module()) m->core.drop_everything();
}

void leave_cards() {
    if (ItemsModule* m = module()) m->core.leave_cards();
}

bool open_hand(Hand hand) {
    ItemsModule* m = module();
    if (m) m->core.open_hand(hand);
    return m != nullptr;
}

bool part_with_everything() {
    ItemsModule* m = playing();
    return !m || m->core.part_with_everything();
}

void keep_shown(rep::EntityId id) {
    if (ItemsModule* m = playing()) m->core.keep_shown(id);
}
void used_up(rep::EntityId id) {
    if (ItemsModule* m = playing()) m->core.used_up(id);
}

bool held_by_enemy(::game::GameObject* object, rep::EntityId enemy, int hand) {
    ItemsModule* m = playing();
    return !m || m->core.with_enemy(m->port.things.of(object), enemy, Place::Kind::EnemyHand, hand, {});
}
bool on_enemy(::game::GameObject* object, rep::EntityId enemy, int link, const Pose& pose) {
    ItemsModule* m = playing();
    return !m || m->core.with_enemy(m->port.things.of(object), enemy, Place::Kind::EnemyBody, link, pose);
}
void let_go(::game::GameObject* object) {
    if (ItemsModule* m = playing()) m->core.let_go(m->port.things.of(object));
}

bool give(::game::GameObject* object, rep::PeerId to, Hand hand) {
    ItemsModule* m = playing();
    const Thing thing = m ? m->port.things.of(object) : 0;
    return thing && m->core.give(thing, to, hand);
}

void keyed(::game::GameObject* object, u64 key) {
    ItemsModule* m = module();
    const Thing thing = m ? m->port.things.of(object) : 0;
    if (!thing) return;
    if (Body* body = m->port.things.find(thing)) body->birth.key = key;
    for (Born& b : m->port.things.born)
        if (b.thing == thing) b.key = key;
    m->core.keyed(thing, key);
    // The game draws a number for each thing, which a recycler rolls its dice with. With the same one on every machine these copies of the
    // level are equal, and nobody has to make his anew because a friend has had it in his hand. Not for what is told already.
    Body* body = m->port.things.find(thing);
    if (body && key != 0 && m->core.entity_of(thing) == rep::kNoEntity && !COOP_MUT("each_draws_a_number_of_its_own")) {
        if (!body->drew) body->drew = body->root->_instanceSeed();
        body->root->_instanceSeed() = i32(u32(key ^ key >> 32) | 1);
    }
}
::game::GameObject* find_keyed(u64 key) {
    ItemsModule* m = module();
    if (!m || key == 0) return nullptr;
    // The core hears of a new one at the end of the frame, or when the scene is finished.
    for (const Born& b : m->port.things.born)
        if (b.key == key) return object_of_thing(*m, b.thing);
    return object_of_thing(*m, m->core.find_keyed(key));
}
rep::EntityId entity_with_key(u64 key) {
    ItemsModule* m = playing();
    return m ? m->core.entity_with_key(key) : rep::kNoEntity;
}

Moving moving(rep::EntityId id) {
    ItemsModule* m = playing();
    const Thing thing = m ? m->core.stand_of(id).thing : 0;
    return thing ? m->port.rails.moving(thing) : Moving{};
}
bool lead(rep::EntityId id, bool in) {
    ItemsModule* m = playing();
    return m && m->core.lead(id, in) != 0;
}
void lead_no_more(rep::EntityId id, bool drawn) {
    if (ItemsModule* m = playing()) m->core.lead_no_more(id, drawn);
}
void show_led(rep::EntityId id, bool on) {
    if (ItemsModule* m = playing()) m->core.show_led(id, on);
}
void pulled(rep::EntityId id, bool on, float times) {
    ItemsModule* m = playing();
    if (const Thing thing = m ? m->core.stand_of(id).thing : 0) m->port.rails.in_a_hand(thing, on, times), m->core.pulled(id, on);
}
rep::EntityId whole_of(rep::EntityId id) {
    ItemsModule* m = playing();
    return m ? m->core.whole_of(id) : id;
}
void each_led(const std::function<void(const Led&)>& f) {
    ItemsModule* m = playing();
    if (!m) return;
    static std::vector<Led> all;  // f ends some of them
    all.clear();
    m->core.each_led([&](rep::EntityId id, Thing, bool in_a_hand) {
        if (const rep::Entity* e = app::registry().find(id)) all.push_back({id, e->owner, in_a_hand});
    });
    for (const Led& one : all) f(one);
}
void each_quick(const std::function<void(Vec3, Vec3)>& f) {
    if (const ItemsModule* m = playing())
        for (const Core::Quick& one : m->core.quick()) f(one.at, one.velocity);
}
rep::EntityId stuck_in(rep::EntityId id, int* link, rep::EntityId* blade) {
    ItemsModule* m = playing();
    const Thing thing = m ? m->core.stand_of(id).thing : 0;
    Port::Cut cut;
    if (!thing || !m->port.stuck_in(thing, cut) || cut.body == rep::kNoEntity) return rep::kNoEntity;
    if (link) *link = cut.link;
    if (blade) *blade = m->core.entity_of(cut.with);
    return cut.body;
}
rep::EntityId said_in(rep::EntityId id) {
    const ItemsModule* m = playing();
    return m ? m->core.said_in(id) : rep::kNoEntity;
}
void take_out(rep::EntityId id) {
    ItemsModule* m = playing();
    if (const Thing thing = m ? m->core.stand_of(id).thing : 0) guard(m->port.singles, "take a blade out of somebody", [&] { m->port.rails.take_out(thing); });
}

void put_there(::game::GameObject* root) {
    if (ItemsModule* m = playing()) m->put_there(root);
}

bool announced() {
    ItemsModule* m = module();
    return !m || m->core.announced();
}

bool unseen(rep::EntityId id) {
    if (ItemsModule* m = playing()) return m->core.unseen(id);
    // Without this feature no goods of the host are here.
    const rep::Entity* e = app::role() != app::Role::None ? app::registry().find(id) : nullptr;
    Place place;
    return e && e->kind == game::kItem && read(e->state(game::item_state::kPlace), place) && place.unpaid != 0;
}

void each_for_sale(const std::function<void(int store, ::game::GameObject*, rep::EntityId)>& f) {
    if (ItemsModule* m = module()) m->core.each_for_sale([&](u8 store, Thing thing, rep::EntityId id) { f(store, thing ? object_of_thing(*m, thing) : nullptr, id); });
}
u64 for_sale_version() {
    ItemsModule* m = module();
    return m ? m->core.for_sale_version() : 0;
}

void release(::game::GameObject* object) {
    ItemsModule* m = module();
    const Thing thing = m ? m->port.things.of(object) : 0;
    if (!thing) return;
    if (Body* body = m->port.things.find(thing)) {
        m->port.things.comes_from(*body, Origin::Play);
        if (!COOP_MUT("released_too_early")) body->settled = true;
    }
    m->core.release(thing);
}

}  // namespace coop::items
