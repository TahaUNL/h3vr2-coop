// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong.Content.Definitions/ItemDef.hpp"
#include "gen/Footlong/DoNotAutoStore.hpp"
#include "gen/Footlong/InteractionHand.hpp"
#include "gen/Footlong/Items.hpp"
#include "gen/Footlong/NPCIdentity.hpp"
#include "gen/Footlong/SerializableObjectRoot.hpp"
#include "gen/Footlong/Sosig.hpp"
#include "gen/Footlong/SosigBody.hpp"
#include "gen/Footlong/SosigHands.hpp"
#include "gen/Footlong/SosigHands_Hand.hpp"
#include "gen/Footlong/SosigHoldable.hpp"
#include "gen/Footlong/SosigWearable.hpp"
#include "gen/Footlong/Throwable.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "il2/il2.hpp"

#include "game/items/glue/game_port.hpp"

#include <algorithm>
#include <utility>

#include "base/log.hpp"
#include "base/mutation.hpp"
#include "game/bodies/bodies.hpp"
#include "game/enemies/enemies.hpp"
#include "game/items/glue/pictures.hpp"
#include "game/items/glue/sizes.hpp"
#include "game/local_player.hpp"
#include "game/scene/scene.hpp"
#include "game/stores/stores.hpp"
#include "game/world/world.hpp"
#include "mod/module.hpp"

namespace coop::items {

namespace g = ::game;
namespace app = mod::app;

namespace {
/// People one can talk to belong to each machine alone, a merchant in a level too, and so does what they have. In the hub that is
/// everybody.
bool with_a_person(g::GameObject* object) {
    const auto person = [](g::Sosig* who) {
        if (scene::current().kind == scene::Kind::Hub) return !COOP_MUT("people_share_in_the_hub");
        return il2::alive(who) && il2::alive(who->identity().get()) && !COOP_MUT("merchants_share");
    };
    auto* holdable = il2::get_component<g::SosigHoldable>(object);
    if (g::SosigHands_Hand* hand = holdable ? holdable->heldBy().get() : nullptr) {
        g::SosigHands* hands = hand->hands();
        return person(il2::alive(hands) ? hands->sosig().get() : nullptr);
    }
    auto* wearable = il2::get_component<g::SosigWearable>(object);
    g::SosigBody* body = wearable ? wearable->WornBy_backing().get() : nullptr;
    return il2::alive(body) && person(body->sosig());
}
const char* name_of(Origin origin) {
    static const char* const names[] = {"in play", "by the scene", "on show", "private", "by the mod"};
    return names[size_t(origin)];
}
}  // namespace

// ---- what the game has

bool GamePort::scene_is_finished() {
    if (!app::works("scene") || COOP_MUT("told_too_early")) return true;
    return scene::built() && (!app::works("world") || world::ready());
}

void GamePort::births(std::vector<Born>& out) {
    if (things.born.empty() || !scene_is_finished()) return;
    for (Born b : things.born) {
        Body* body = things.find(b.thing);
        if (!body) continue;  // it has not lived to see the end of the frame
        guard(singles, "look at a new thing", [&] {
            b.origin = origin_of(*body);
            if (b.def != content::kNone) return;
            b.def = body->def = Things::definition_of(body->root);
            if (b.def != content::kNone) return;  // it was made before the table was there
            // Out of another pack: that is no fault of anything, and comes from where all things come from (more_here).
            if (content::asset<g::ItemDef>(il2::to_utf8(body->root->_itemDef()._refId)) != nullptr) return;
            COOP_WARN("items: %s has no definition that others could build it from, and stays with my player", il2::name_of(body->object.get()).c_str());
            if (!COOP_MUT("nameless_things_are_shared")) b.origin = Origin::Private;
        });
        // When this feature comes back it is asked again, and by then he can have lost his hat.
        if (!COOP_MUT("lost_hats_are_new")) body->birth.origin = b.origin;
        out.push_back(b);
        COOP_DEBUG("items: thing %u is %s, made %s%s", b.thing, (b.def != content::kNone ? std::string(content::ref_id(b.def)) : il2::name_of(body->object.get()) + ", which only this game has").c_str(), name_of(b.origin),
                   b.key ? ", with a name" : "");
    }
    things.born.clear();
}

/// Who has made it does not always say where it belongs.
Origin GamePort::origin_of(const Body& body) {
    const Born& b = body.birth;
    if (b.key) return Origin::World;
    if (b.thing == 0) return Origin::Play;  // it came with something that the scribe has built
    if (b.origin != Origin::Play) return b.origin;
    // What it says of itself is where it once came from. The marker stays on a horseshoe for good, and who has had one in his hand has it for everybody.
    if (body.settled && !COOP_MUT("what_he_has_is_asked_again")) return Origin::Play;
    if (with_a_person(body.object)) return Origin::OnShow;
    if (scene::current().kind == scene::Kind::Hub) {
        // What a quest puts out carries the game's own marker: nobody's until somebody takes it, so it is never stored. Each player
        // has the quests of his own.
        const auto* marker = il2::get_component<g::DoNotAutoStore>(body.object.get());
        const bool of_a_quest = marker && const_cast<g::DoNotAutoStore*>(marker)->get_enabled();
        return of_a_quest && !COOP_MUT("quest_guns_are_shared") ? Origin::OnShow : Origin::Play;
    }
    // The level of the host has made things of its own on this machine, all before my player comes out of his tube. What he
    // has brought along is in his hands, in his slots, or in the tube. So has a sandbox that puts something on its tables.
    if (body.early && (scene::blocks_spawns() || (app::is_client() && !COOP_MUT("a_sandbox_is_his"))) && where(b.thing).in == Spot::In::Open && !in_my_hands(b.thing) && !COOP_MUT("the_level_is_his")) return Origin::World;
    return Origin::Play;
}

bool GamePort::in_my_hands(Thing thing) {
    things.group(thing, bodies_);
    for (Hand hand : {kLeft, kRight}) {
        held_.clear();
        holding.held(hand, held_);
        for (const Body* b : bodies_)
            if (std::find(held_.begin(), held_.end(), b->number) != held_.end()) return true;
    }
    return false;
}

void GamePort::held(Hand hand, std::vector<Thing>& out) {
    guard(singles, "look into a hand", [&] { holding.held(hand, out); });
}
EntityId GamePort::handle_in(Hand hand) {
    return ask("look for a handle", rep::kNoEntity, [&] { return holding.handle_in(hand); });
}
bool GamePort::grasping(Hand hand) {
    return ask("look at the grip of a hand", false, [&] { return holding.grasping(hand); });
}
void GamePort::in_slots(std::vector<Thing>& out) {
    guard(singles, "look into the holsters", [&] { holding.in_slots(out); });
}

Spot GamePort::where(Thing thing) {
    // One that cannot be asked is still there: whoever is told that it is gone ends it for everybody.
    Spot spot{things.find(thing) ? Spot::In::Open : Spot::In::Gone};
    guard(singles, "ask where a thing is", [&] { spot = holding.where(thing); });
    return spot;
}

void GamePort::group(Thing thing, std::vector<Thing>& out) {
    out.clear();
    guard(singles, "ask what a thing is joined to", [&] {
        things.group(thing, bodies_);
        for (const Body* body : bodies_) out.push_back(body->number);
    });
    if (out.empty() && things.find(thing)) out.push_back(thing);
}

void GamePort::stored_in(Thing thing, std::vector<Thing>& out) {
    guard(singles, "look into a bag", [&] { holding.stored_in(thing, out); });
}
bool GamePort::more_here() { return things.more(); }
bool GamePort::only_here(Thing thing) {
    return ask("ask whether only this game has a thing", false, [&] {
        const Body* body = things.find(thing);
        return body && things.only_here(*body);
    });
}
bool GamePort::strange(Thing thing) {
    return ask("ask whether a thing itself is only here", false, [&] {
        const Body* body = things.find(thing);
        return body && things.strange_itself(*body);
    });
}
u16 GamePort::tell_as_another(Thing thing, bool on) {
    return ask("tell a thing as another one", content::kNone, [&] {
        Body* body = things.find(thing);
        if (!body) return content::kNone;
        body->told = on ? content::stand_in(content::asset<g::ItemDef>(il2::to_utf8(body->root->_itemDef()._refId))) : content::kNone;
        return body->told;
    });
}
bool GamePort::card(Thing thing) {
    return ask("ask whether a thing is a card", false, [&] { return holding.card(thing); });
}

bool GamePort::irreplaceable(Thing thing) {
    return ask("ask whether a thing may be lost", false, [&] { return holding.irreplaceable(thing); });
}
bool GamePort::hangs(Thing thing) {
    return ask("ask whether a bag hangs in the air", false, [&] { return scribe.hangs(thing); });
}
bool GamePort::opened(Thing thing, Opened& out) {
    return ask("ask whether a bag is open", false, [&] { return holding.is_bag(thing) && scribe.opened(thing, out); });
}
Pose GamePort::pose(Thing thing) {
    return ask("ask for the pose of a thing", Pose{}, [&] { return rails.pose(thing); });
}
bool GamePort::jumped(Thing thing) {
    return ask("ask whether a thing has jumped", false, [&] { return holding.jumped(thing); });
}
bool GamePort::asleep(Thing thing) {
    // The crane of a revolver is moved by the gun's own script: it can swing long after the engine has put its body to sleep.
    return ask("ask whether a thing sleeps", false, [&] { return rails.asleep(thing) && (!scribe.may_swing(thing) || COOP_MUT("who_sleeps_does_not_swing")); });
}
bool GamePort::stuck_in(Thing thing, Cut& out) {
    return ask("ask what a thing is stuck in", false, [&] { return rails.stuck_in(thing, out); });
}
u32 GamePort::mark(Thing thing) {
    return ask("look for changes of a thing", u32(0), [&] { return scribe.mark(thing); });
}
bool GamePort::at_rest(Thing thing) {
    return ask("ask whether a thing is at rest", true, [&] { return scribe.at_rest(thing); });
}

void GamePort::save(Thing thing, const Content* before, Saved& out, bool alone) {
    guard(singles, "write a thing down", [&] {
        if (holding.is_bag(thing)) scribe.see_the_hammers(thing);
        scribe.save(thing, before, out, alone);
    });
}

// ---- making and ending

Progress GamePort::build(u32 job, const BuildOrder& order, std::vector<Thing>& out) {
    const Progress progress = ask("build a thing", Progress::Failed, [&] { return scribe.build(job, order, out, take_out_of_the_world_); });
    if (progress != Progress::Done || !out.empty()) return progress;
    return Progress::Failed;
}
void GamePort::cancel_build(u32 job) {
    guard(singles, "stop building a thing", [&] { scribe.cancel(job, take_out_of_the_world_); });
}
bool GamePort::is_bag(Thing thing) {
    return ask("ask whether a thing is a bag", false, [&] { return holding.is_bag(thing) && scribe.is_bag(thing); });
}
Progress GamePort::follow(u32 job, Thing bag, const Changes& changes) {
    return ask("change a bag", Progress::Failed, [&] { return scribe.follow(job, bag, changes, take_out_of_the_world_); });
}
void GamePort::destroy(Thing thing) {
    guard(singles, "take a thing out of the world", [&] { rails.destroy(thing); });
}

// ---- how a group stands

void GamePort::make_live(Thing thing, Vec3 velocity) {
    guard(singles, "give a thing back to the game", [&] { rails.make_live(thing, velocity); });
}
void GamePort::put_on_rails(Thing thing) {
    guard(singles, "put a thing on rails", [&] { rails.put_on_rails(thing); });
}
bool GamePort::off_the_rails(Thing thing) {
    const bool off = ask("ask whether a thing is on its rails", false, [&] { return rails.off_the_rails(thing); });
    // Some script of the game moves what is somebody else's. Nobody sees it, for it is put back at once.
    if (off && (++derailed_ <= 20 || derailed_ % 100 == 0))
        guard(singles, "name what has left its rails", [&] {
            if (const Body* body = things.find(thing)) COOP_INFO("items: %s had come off its rails (%d times so far)", std::string(content::ref_id(body->def)).c_str(), derailed_);
        });
    return off;
}
void GamePort::park(Thing thing) {
    guard(singles, "park a thing", [&] { rails.park(thing); });
}
void GamePort::move(Thing thing, const Pose& to) {
    guard(singles, "move a thing", [&] { rails.move(thing, to); });
}
void GamePort::hide(Thing thing, bool hidden) {
    guard(singles, "hide a thing", [&] { rails.hide(thing, hidden); });
}
void GamePort::in_a_body(Thing thing, bool inside) {
    guard(singles, "put a thing into a body", [&] { rails.in_a_body(thing, inside); });
}
void GamePort::out_of_reach(Thing thing, bool on) {
    guard(singles, "keep my player's hands off a thing", [&] { rails.out_of_reach(thing, on); });
}
void GamePort::in_a_hand(Thing bag, bool on, bool reachable) {
    guard(singles, "put a bag into somebody's hand", [&] {
        rails.open_in_a_hand(bag, on, reachable);
        if (!on) scribe.is_in_no_hand(bag);
    });
}
void GamePort::show_open(Thing bag, const Opened& now, bool held, bool at_once) {
    guard(singles, "show an open bag", [&] { scribe.show_open(bag, now, held, at_once); });
}
bool GamePort::folds(Thing bag) { return scribe.folds(bag); }

/// The farthest corner of a cell is 0.47 m from the middle of its bag, in every bag of the game, and a hand finds what is 8 cm away.
bool GamePort::near_a_hand(Thing bag) {
    constexpr float kNear = 0.8f;
    const local::Player& me = local::player();
    if (!me.there || !me.alive) return false;
    const Vec3 at = rails.pose(bag).p;
    return distance(at, me.hand[kLeft].palm) < kNear || distance(at, me.hand[kRight].palm) < kNear;
}
bool GamePort::lay_of(Thing bag, Thing what, Lay& out, std::vector<Thing>& all) {
    return ask("see where a thing was in a bag", false, [&] { return scribe.lay_of(bag, what, out, all); });
}
bool GamePort::as_told(const std::vector<Thing>& all, const Content& content) {
    return ask("compare what has come out of a bag", false, [&] { return scribe.as_told(all, content); });
}
bool GamePort::lies_in(const std::vector<Thing>& all, const Content& bag) {
    return ask("see whether a thing is in a bag", false, [&] { return scribe.lies_in(all, bag); });
}
bool GamePort::take_out(Thing bag, const Lay& at, std::vector<Thing>& out) {
    return ask("take a thing out of a bag", false, [&] {
        if (!scribe.lies_at(bag, at, out)) return false;
        if (at.one && out.size() > 1) {
            out.resize(1);
            return holding.take_one_off(out.front());
        }
        scribe.keep_the_order(out);
        holding.take_away(out.front());
        return true;
    });
}
bool GamePort::laid(Thing bag, Thing what, Into& out, bool& stack) {
    return ask("see where a thing was put in a bag", false, [&] { return scribe.laid(bag, what, out, stack); });
}
bool GamePort::put_in(Thing bag, Thing what, const Into& at) {
    return ask("put a thing into a bag", false, [&] { return scribe.put_in(bag, what, at); });
}
void GamePort::put_back(Thing bag, const std::vector<Thing>& all) {
    guard(singles, "put a thing back into a bag", [&] { holding.put_into(bag, all); });
}
bool GamePort::moved_here(EntityId body) {
    return app::is_host() && app::works("blows") && ask("ask whose body it is", false, [&] { return enemies::sosig_of(body) != nullptr; });
}
void GamePort::lead(Thing thing) {
    guard(singles, "wake a thing up", [&] { rails.lead(thing); });
}
void GamePort::unseen(Thing thing, bool on) {
    guard(singles, "take a thing out of sight", [&] { rails.unseen(thing, on); });
}
bool GamePort::can_strike(Thing thing) {
    return ask("ask whether one can strike with a thing", false, [&] { return rails.can_strike(thing); });
}
Port::Strikes GamePort::strikes(u16 def) {
    if (!app::works("blows")) return Strikes::No;
    return ask("ask how one strikes with a thing", Strikes::No, [&] {
        const Size* size = size_of(def);
        return size ? size->strikes : Strikes::Unknown;
    });
}
bool GamePort::adopt(Thing thing, const Cut& cut) {
    return ask("join a blade to somebody", false, [&] { return rails.adopt(thing, cut); });
}
void GamePort::hand_over(Thing from, Thing to) {
    guard(singles, "hand a cut over", [&] { rails.hand_over(from, to); });
}
void GamePort::draw_out(Thing thing) {
    guard(singles, "pull a blade out of somebody", [&] { rails.draw_out(thing); });
}
void GamePort::leave_in_him(Thing thing) {
    guard(singles, "leave a blade in somebody", [&] { rails.leave_in_him(thing); });
}
void GamePort::comes_off_the_blades(Thing thing) {
    guard(singles, "take a thing off a blade", [&] { rails.comes_off_the_blades(thing); });
}

bool GamePort::separate(Thing thing) {
    // What came off a stack in a pocket would stay switched off, and be in no pocket any more.
    return ask("take a thing off another one", false, [&] { return holding.unstack(thing) || rails.separate(thing); });
}

bool GamePort::in_a_player(Thing thing) {
    return ask("ask whether a thing is inside of somebody", false, [&] { return rails.in_a_player(thing); });
}
void GamePort::let_players_pass(Thing thing, bool on) {
    guard(singles, "let players pass a thing", [&] { rails.let_players_pass(thing, on); });
}

// ---- my player

void GamePort::take_away(Thing thing) {
    guard(singles, "take a thing out of my player's hands", [&] { holding.take_away(thing); });
}
void GamePort::open_hand(Hand hand) {
    guard(singles, "open a hand", [&] { holding.open_hand(hand); });
}
bool GamePort::put_in_hand(Hand hand, Thing thing) {
    return ask("put a thing into a hand", false, [&] { return holding.put_in_hand(hand, thing); });
}
bool GamePort::put_on_him(Thing thing) {
    return ask("put a thing into a holster or a bag", false, [&] { return holding.put_on_him(thing); });
}
bool GamePort::stands_at(Vec3& out) {
    const local::Player& me = local::player();
    if (!me.there || !me.alive || (app::works("bodies") && bodies::my_life() != bodies::Life::Alive)) return false;
    out = me.eyes.p;
    return true;
}

// ---- what others have

namespace {
/// Stands in where even an empty ghost cannot be made.
struct NoPicture final : GamePicture {
    void fill_from(Thing) override {}
    void read() override {}
    void streamed(rep::FieldId) override {}
    void state_changed(rep::FieldId) override {}
    bool complete() const override { return false; }
    bool failed() const override { return true; }
    void update(PeerId) override {}
    void place(const Pose&, float) override {}
    void show(bool) override {}
};
struct NoLook final : Look {
    void write(Thing) override {}
    void stop() override {}
    void restart() override {}
};
}  // namespace

std::unique_ptr<Picture> GamePort::picture(EntityId item, u16 def) {
    std::unique_ptr<Picture> made;
    guard(singles, "make a picture", [&] { made = std::make_unique<GhostPicture>(singles, things, item, def); });
    return made ? std::move(made) : std::make_unique<NoPicture>();
}
std::unique_ptr<Look> GamePort::look(EntityId item, u16 def) {
    std::unique_ptr<Look> made;
    guard(singles, "watch a thing for the others", [&] { made = std::make_unique<GhostLook>(singles, things, item, def); });
    return made ? std::move(made) : std::make_unique<NoLook>();
}

void GamePort::set_handle(EntityId item, u16 def, const Pose& at, const Place* on, Vec3 moved, Thing like) {
    guard(singles, "put up a handle", [&] { holding.set_handle(item, def, at, on, moved, like); });
}
void GamePort::no_handle(EntityId item) {
    guard(singles, "take a handle away", [&] { holding.no_handle(item); });
}
void GamePort::lock_pocket(const Place& place, u16 def, Vec3 moved) {
    guard(singles, "show a locked holster", [&] { holding.lock_pocket(place, def, moved); });
}

bool GamePort::pose_of(EntityId body, int link, Pose& out) { return app::pose_of(body, link, out); }
bool GamePort::is_person(EntityId body) {
    return ask("ask whether somebody can be talked to", false, [&] { return enemies::is_person(body); });
}
bool GamePort::a_stranger(EntityId body) {
    return ask("ask whether somebody stands here", false, [&] { return enemies::unseen(body); });
}

bool GamePort::slot_pose(PeerId player, u8 slot, Pose& out, Pose& body) {
    return ask("ask where a holster hangs", false, [&] { return bodies::part_pose(player, bodies::kSlots + slot, out) && bodies::part_pose(player, bodies::kTorso, body); });
}
bool GamePort::away(PeerId player) {
    return ask("ask whether somebody is away", false, [&] {
        const bodies::RemotePlayer* other = bodies::other(player);
        return other && (other->silent || (other->comes && !COOP_MUT("robbed_in_the_tube")));
    });
}
Port::InTube GamePort::in_tube(PeerId player, u8 hands, Vec3& moved) {
    return ask("ask whether somebody is in a tube", InTube::No, [&] {
        switch (bodies::in_tube(player, hands & 1 ? local::kLeft : local::kRight, moved)) {
            case bodies::InTube::No: break;
            case bodies::InTube::Unseen: return InTube::Unseen;
            case bodies::InTube::Comes: return InTube::Comes;
        }
        return InTube::No;
    });
}
const Measures* GamePort::measures(u16 def) {
    return ask("ask how large a thing is", static_cast<const Measures*>(nullptr), [&] { return static_cast<const Measures*>(size_of(def)); });
}
void GamePort::unholstered(Thing thing, Hand hand) {
    guard(singles, "sound of a holster", [&] {
        Body* body = things.find(thing);
        g::Throwable* one = body ? il2::get_component<g::Throwable>(body->object.get()) : nullptr;
        // As Pocket.RemoveFromPocket does it, but at my hand. What a thing says that I am just getting is not heard (sound/gate.cpp); what my hands
        // do is, and the others hear it too: he at his hip, where my hand is.
        g::InteractionHand* at = local::hand(hand);
        // Out of a grid the game has just played it, at the bag of a friend, where nobody hears it (sound/gate.cpp), and does not do so twice.
        if (il2::alive(one)) one->soundCooldown().Reset();
        if (il2::alive(one) && at) one->PlayUnholsterSound(COOP_MUT("holsters_sound_from_the_thing") ? one->get_transform() : at->get_transform());
    });
}
/// The same for what goes into a bag: at the hand that has let go of it, which is the one that is nearer to it.
void GamePort::holstered(Thing thing) {
    guard(singles, "sound of a bag", [&] {
        Body* body = things.find(thing);
        g::Throwable* one = body ? il2::get_component<g::Throwable>(body->object.get()) : nullptr;
        const local::Player& me = local::player();
        const Vec3 at = rails.pose(thing).p;
        const Hand near = distance(at, me.hand[kLeft].palm) < distance(at, me.hand[kRight].palm) ? kLeft : kRight;
        g::InteractionHand* hand = local::hand(near);
        if (!il2::alive(one) || !hand) return;
        one->soundCooldown().Reset();
        one->PlayHolsterSound(hand->get_transform());
    });
}
bool GamePort::eyes(PeerId player, Vec3& out) {
    Pose head;
    if (!ask("ask for the eyes of a player", false, [&] { return bodies::part_pose(player, bodies::kHead, head); })) return false;
    out = head.p;
    return true;
}

bool GamePort::let_player_take(Thing thing, PeerId player) {
    return ask("let a player take what an enemy has", false, [&] {
        Body* body = things.find(thing);
        return body && enemies::let_player_take(body->object, player);
    });
}
bool GamePort::sample_due(EntityId enemy) {
    return ask("ask when an enemy is sampled", true, [&] { return enemies::sample_due(enemy); });
}
double GamePort::sample_interval(EntityId enemy) {
    return ask("ask how often an enemy is sampled", 1.0 / 36, [&] { return enemies::sample_interval(enemy); });
}
void GamePort::led_by_a_blade(EntityId enemy) {
    guard(singles, "say who has a blade of a player in him", [&] { enemies::led_by_a_blade(enemy); });
}

// ---- the scene

bool GamePort::sells(u8 store) { return stores::common(store); }
bool GamePort::on_a_shut_shelf(u16 def, const Vec3& place) { return content::ref_id(def).ends_with("/StoreBox") && stores::shut_at(place); }
void GamePort::comes_to_me(Thing thing, bool by_itself) {
    guard(singles, "tell the stores whose a box is now", [&] {
        if (const Body* body = things.find(thing)) stores::comes_to_me(body->object, by_itself);
    });
}

bool GamePort::belongings_stay_with_their_owner() {
    return ask("ask where we are", false, [&] { return scene::current().kind == scene::Kind::Hub; });
}

void GamePort::clear(Clear what) {
    guard(singles, "clear up", [&] {
        switch (what) {
            case Clear::EmptyMagazines: return g::Items::ClearUnequippedEmptyRoundContainers();
            case Clear::AllMagazines: return g::Items::ClearUnequippedRoundContainers();
            case Clear::Weapons: return g::Items::ClearUnequippedWeaponry();
            case Clear::Everything: return g::Items::ClearUnequippedItems();
        }
    });
}

}  // namespace coop::items
