// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong.Content.Definitions/Currencies.hpp"
#include "gen/Footlong.Content.Definitions/FacilityFlagDef.hpp"
#include "gen/Footlong.Content.Definitions/SceneDef.hpp"
#include "gen/Footlong/DifficultyManager.hpp"
#include "gen/Footlong/DifficultyManager_Damage.hpp"
#include "gen/Footlong/DifficultyManager_Difficulty.hpp"
#include "gen/Footlong/DifficultyManager_PowerupDuration.hpp"
#include "gen/Footlong/EconomyManager.hpp"
#include "gen/Footlong/FLSceneManager.hpp"
#include "gen/Footlong/FlagManager.hpp"
#include "gen/Footlong/HubPlayerStateSaver.hpp"
#include "gen/Footlong/Input.hpp"
#include "gen/Footlong/Input_XRHand.hpp"
#include "gen/Footlong/Input_XRKeyCode.hpp"
#include "gen/Footlong/Pause.hpp"
#include "gen/Footlong/Player.hpp"
#include "gen/Footlong/RaycastCharacterController.hpp"
#include "gen/Footlong/SavedPlayerState.hpp"
#include "gen/Footlong/SavedPlayerState_SavedHoldingInHand.hpp"
#include "gen/Footlong/SavedPlayerState_SavedPocketState.hpp"
#include "gen/Footlong/SavedPlayerState_SavedWearableSlot.hpp"
#include "gen/Footlong/SceneTransitionPlayerState.hpp"
#include "gen/Footlong/Singleton_1.hpp"
#include "gen/Footlong/SosigExtruder.hpp"
#include "gen/Footlong/SosigGrinder.hpp"
#include "gen/Footlong/StatusEffectCollection_SavedState.hpp"
#include "gen/Footlong/TimeManager.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "il2/il2.hpp"

#include "game/scene/glue/stage.hpp"

#include <algorithm>
#include <memory>
#include <utility>

#include "base/log.hpp"
#include "base/mutation.hpp"
#include "game/applying.hpp"
#include "game/bodies/bodies.hpp"
#include "game/content.hpp"
#include "game/enemies/enemies.hpp"
#include "game/items/items.hpp"
#include "game/local_player.hpp"
#include "game/map/map.hpp"
#include "game/run/glue/earned.hpp"
#include "game/scene/glue/rooms.hpp"
#include "game/world/world.hpp"
#include "mod/module.hpp"
#include "mod/session.hpp"

namespace coop::scene::glue {

namespace app = mod::app;
namespace fast = il2::fast;
using ::game::FLSceneManager;
using ::game::HubPlayerStateSaver;
using ::game::SavedPlayerState;
using ::game::SosigExtruder;
using ::game::SosigGrinder;

namespace {

constexpr double kLookAtExits = 0.15;  // seconds between two looks at where somebody stands

::game::EconomyManager* purse() {
    ::game::EconomyManager* e = ::game::EconomyManager::_instance();
    return il2::alive(e) ? e : nullptr;
}

::game::TimeManager* time_manager() {
    ::game::TimeManager* t = ::game::TimeManager::_instance();
    return il2::alive(t) ? t : nullptr;
}

}  // namespace

// ---- the stage

namespace {
Stage* g_stage = nullptr;
}

Stage* stage() { return g_stage && g_stage->feature.on() ? g_stage : nullptr; }
Stage* any_stage() { return g_stage; }

Stage& make_stage(Feature& feature) {
    // Never destroyed: when the process ends the game has gone before us.
    if (g_stage == nullptr) g_stage = new Stage{feature};
    return *g_stage;
}

void Stage::look() {
    if (!watch.look()) return;
    body.new_scene();
    ghost.new_scene();
    machines.new_scene();
    level.new_scene();
    report.new_scene(app::frame().now);
    death_screen.new_scene();
    port.new_scene();
}

Pose Stage::feet() const {
    ::game::Player* player = rig();
    if (player == nullptr) return {};
    const Vec3 ahead = fast::rotation(player->_transHead()) * Vec3{0, 0, 1};
    return {fast::position(player->get_transform()), yaw_towards(ahead)};
}

void Stage::let_go() {
    core.let_go();
    ghost.update(false, false);
    const Seen& seen = core.seen();
    if (rig() && !seen.loading && (body.taken() || seen.dead)) body.revive();
    else body.release();
    body.keep_dead(false);
    machines.alone();
    death_screen.show({});
    begin_anew();
}

void Stage::begin_anew() {
    const Stood stood = core.stood();
    std::destroy_at(&core);
    std::construct_at(&core, port, stood);
}

// ---- the port

void GamePort::new_scene() {
    at_exit_ = {};
    gate_passed_ = false;
}

template <class F>
bool GamePort::safely(const char* what, F&& f) {
    return guard(s_.feature, what, std::forward<F>(f));
}

Seen GamePort::look() {
    s_.look();
    const Scene& here = s_.watch.scene();
    Seen seen;
    seen.scene = here.ref;
    seen.visit = here.visit;
    seen.loading = Watch::loading();
    if (here.kind == Kind::Facility) {
        seen.level = Watch::level();
        seen.progress = Watch::progress();
    }
    const bool world = app::works("world");
    seen.built = s_.watch.built(app::frame().now, app::frame().number) && (!world || world::ready()) &&
                 (!app::is_host() || !app::works("enemies") || enemies::ready() || COOP_MUT("enemies_come_later")) && (!app::is_host() || !app::works("items") || items::announced());
    seen.settled = !world || world::level_ready();
    seen.other_level = world && world::level() == world::Level::Different;
    if (::game::Player* player = rig()) {
        seen.dead = player->_isDead();
        seen.resetting = player->IsResetting_backing();
    }
    seen.grinding = s_.machines.grinding() || s_.body.fading(app::frame().now);
    seen.in_tube = s_.machines.in_tube();
    if (const float speed = ::game::TimeManager::GameTimeScale_backing(); speed > 0) seen.speed = speed;
    if (seen.level == LevelState::Playing) {
        s_.level.look_at_the_start();
        seen.loot_tube = s_.level.loot_tube();
        seen.gate_ahead = !gate_passed_ && s_.level.has_gate() && !(world && world::past_airlock());
    }
    return seen;
}

bool GamePort::travel(std::string_view scene, Keep keep, bool health) {
    if (Watch::loading()) return false;
    safely("go to another scene", [&] {
        auto* def = content::asset<::game::SceneDef>(scene);
        if (def == nullptr) il2::fail("there is no scene %s", std::string(scene).c_str());
        Body::lift_pause();
        COOP_INFO("scene: off to %s, things %d, health %d", std::string(scene).c_str(), int(keep), int(health));
        FLSceneManager::SceneTransitionAsync(def, ::game::SceneTransitionPlayerState(i32(keep)), health);
    });
    return Watch::loading();
}

void GamePort::grind() {
    const bool ground = safely("grinder under my player", [&] {
        Body::lift_pause();
        SosigGrinder* grinder = s_.machines.grinder_for(s_.feet());
        if (grinder == nullptr) return s_.body.fade_out(app::frame().now);
        s_.machines.used(grinder);
        s_.body.ground();
        il2::Hook<SosigGrinder::M::GrindPlayer>::original(grinder);
    });
    if (!ground) safely("fade out", [&] { s_.body.fade_out(app::frame().now); });
}

void GamePort::enter_tube(const run::Place* place) {
    const bool taken = s_.body.taken();
    bool in = false;
    safely("tube", [&] {
        SosigExtruder* tube = place && !place->shared ? s_.machines.tube_at(place->exit) : nullptr;
        if (tube == nullptr) tube = s_.machines.stock();
        if (tube == nullptr) return;
        s_.body.release_blind();
        s_.machines.used(tube);
        il2::Hook<SosigExtruder::M::ExtrudePlayer>::original(tube);
        in = s_.machines.in_tube();
    });
    if (in) return;
    COOP_WARN("scene: no tube lets my player out");
    safely("without a tube", [&] { taken ? s_.body.revive() : s_.body.release(); });
}

bool GamePort::tube_busy() {
    bool busy = false;
    safely("who is in the tube", [&] { busy = s_.machines.enemy_in_stock(); });
    return busy;
}

void GamePort::put_down(const Pose& feet) {
    safely("beside the tube", [&] {
        if (::game::Player* player = rig(); player && !COOP_MUT("nobody_puts_him_down")) player->Teleport(feet.p, feet.q * Vec3{0, 0, 1}, false);
    });
}

void GamePort::set_return_point(const Pose& feet) {
    safely("way back", [&] { s_.body.set_way_back(feet); });
}

std::optional<Pose> GamePort::own_tube() {
    std::optional<Pose> exit;
    safely("my tube", [&] {
        if (SosigExtruder* tube = s_.machines.stock()) exit = Machines::exit_of(tube);
    });
    return exit;
}

std::optional<Vec3> GamePort::my_feet() const {
    if (rig() == nullptr) return std::nullopt;
    return s_.feet().p;
}

bool GamePort::room_for_tube(const Pose& exit, const Pose& from) {
    bool room = false;
    safely("room for a tube", [&] { room = glue::room_for_tube(exit, from, my_feet()); });
    return room;
}

std::optional<Vec3> GamePort::room_to_stand(Vec3 near_here, const Pose& from) {
    std::optional<Vec3> feet;
    safely("room to stand", [&] { feet = glue::room_to_stand(near_here, from, my_feet()); });
    return feet;
}

// ---- things and the run

bool GamePort::things_are_his() {
    const Kind here = s_.watch.scene().kind;
    if (here != Kind::Facility && here != Kind::Scoreboard) return here == Kind::Hub;
    bool his = false;
    safely("whose things", [&] { his = run::glue::RunObject::lets_bring_things_now(); });
    return his;
}

bool GamePort::lets_bring_things(const RunInfo& run) {
    bool may = false;
    safely("may he bring things", [&] { may = run::glue::RunObject::lets_bring_things(run); });
    return may;
}

std::optional<RunInfo> GamePort::read_run() {
    std::optional<RunInfo> run;
    safely("read the run", [&] {
        run = s_.run.read();
        if (run) run->flags = s_.level.flags();
    });
    return run;
}

u64 GamePort::run_id() {
    u64 id = 0;
    safely("which run", [&] { id = s_.run.id(); });
    return id;
}

std::optional<LevelResult> GamePort::read_result() {
    std::optional<LevelResult> result;
    safely("read the result", [&] { result = run::glue::RunObject::result(); });
    return result;
}

std::vector<u8> GamePort::explored() {
    std::vector<u8> all;
    safely("what is open in the level", [&] { all = map::explored(); });
    return all;
}

std::string GamePort::missing(const WorldInfo& info) {
    std::string what = "the scene";  // when even that cannot be found out
    safely("what is missing", [&] { what = run::glue::RunObject::missing(info); });
    return what;
}

void GamePort::build_run(const RunInfo& run) {
    safely("build the run", [&] { s_.run.build(run); });
}
void GamePort::set_stage(run::Stage stage) {
    safely("next level", [&] { run::glue::RunObject::set_stage(stage); });
}
void GamePort::clear_run() {
    safely("forget the run", [] { run::glue::RunObject::clear(); });
}

bool GamePort::set_untouched() {
    bool untouched = false;
    safely("what the start room has given him", [&] { untouched = s_.level.set_untouched(); });
    return untouched;
}

void GamePort::send_off_loot() {
    safely("send off the loot", [&] { s_.level.send_off_loot(); });
}

void GamePort::pass_gate() {
    gate_passed_ = true;
    safely("through the gate", [&] { s_.level.pass_gate(); });
}

std::shared_ptr<Earnings> GamePort::earnings(const run::LevelId& here) {
    std::shared_ptr<Earnings> all;
    safely("what he has earned", [&] { all = run::glue::earned_here(s_.run.level(here)); });
    return all;
}

bool GamePort::give_back(Earnings& earned) {
    bool given = false;
    safely("what he had earned", [&] { given = run::glue::give_back(static_cast<run::glue::Earned&>(earned)); });
    return given;
}

/// An error in the middle of it must not bring the same things once more.
Port::Paid GamePort::pay_out(Earnings& earned) {
    auto& all = static_cast<run::glue::Earned&>(earned);
    if (!run::glue::can_be_paid()) return Paid::NotNow;
    Paid paid = Paid::Points;
    safely("his loot into his stash", [&] {
        if (run::glue::loot_into_his_stash(all)) paid = Paid::Loot;
    });
    safely("experience for his points", [&] { run::glue::experience_for(all); });
    return paid;
}

void GamePort::set_time(float seconds) {
    safely("the time of the level", [&] { run::glue::set_time(seconds); });
}

void GamePort::set_alarm() {
    safely("an alarm of the level", [] { run::glue::set_alarm(); });
}

void GamePort::finish_level(const run::Exit& exit) {
    safely("the end of the level", [&] {
        Body::lift_pause();
        s_.level.finish(exit);
    });
}

void GamePort::lose_level() {
    safely("the end of the run", [&] {
        Body::lift_pause();
        s_.level.lose();
    });
}

bool GamePort::levels_grow() const { return app::works("run"); }

i32 GamePort::loadout_price(const RunInfo& run) {
    i32 price = 0;
    safely("price of the loadout", [&] { price = run::glue::RunObject::loadout_price(run); });
    return price;
}

i32 GamePort::money() {
    i32 money = 0;
    safely("my money", [&] { money = purse() ? ::game::EconomyManager::get_CurrentMoney() : 0; });
    return money;
}

void GamePort::pay(i32 amount) {
    safely("pay for the loadout", [&] {
        ::game::Currencies price{};
        price.Money = amount;
        if (purse()) ::game::EconomyManager::SubtractCurrency(price);
    });
}

bool GamePort::can_be_saved(const RunInfo& run) {
    bool can = false;
    safely("can the run be saved", [&] { can = run::glue::RunObject::can_be_saved(run); });
    return can;
}

std::string GamePort::place_of(const RunInfo& run) {
    std::string name;
    safely("the name of a level", [&] { name = run::glue::RunObject::place_of(run); });
    return name;
}

// ---- those who can be locked up in a level

std::optional<run::Values> GamePort::own_people() {
    std::optional<run::Values> all;
    safely("whom he has found", [&] {
        if (!il2::alive(::game::FlagManager::_instance().get())) return;
        run::Values now{};
        for (size_t i = 0; i < now.size(); i++) now[i] = u8(std::clamp(run::glue::Level::in_his_save(run::kPeople[i].flag).value_or(0), 0, 255));
        all = now;
    });
    return all;
}

Port::Found GamePort::found(int who) {
    Found result = Found::NotNow;
    safely("somebody is found", [&] {
        const std::string_view flag = run::kPeople[size_t(who)].flag;
        if (!il2::alive(::game::FlagManager::_instance().get())) return;
        result = Found::HadHim;
        const auto now = run::glue::Level::in_his_save(flag);
        if (!now || *now >= run::kFound) return;  // or this game does not have him
        result = Found::New;                      // whatever the game says to it: once is enough
        const coop::game::Applying for_himself(COOP_MUT("nobody_counts_whom_he_finds") ? coop::game::Applying::Credit::Nobody : coop::game::Applying::Credit::LocalPlayer);
        ::game::FlagManager::SetFlagValue(content::asset<::game::FacilityFlagDef>(flag), run::kFound, false);
    });
    return result;
}

bool GamePort::stands_by(int who) {
    bool near = false;
    safely("is he beside him", [&] {
        if (::game::Player* player = rig()) near = s_.level.stands_by(run::kPeople[size_t(who)].flag, fast::position(player->_transHead()));
    });
    return near;
}

Bytes GamePort::told_by(rep::PeerId peer) {
    const net::Peer* p = mod::session::player(peer);
    return p ? Bytes(p->about) : Bytes();
}

// ---- his things in his own save

/// The game's own function, which works in every scene, asks the player of the scene for his state. The one at the results has nothing on him: what he
/// carries is on its way to the next scene. So that is the answer then, as the hub would save it, which is without the health.
bool GamePort::keep_in_the_hub() {
    bool kept = false;
    safely("his things into his own save", [&] {
        ::game::Player* player = rig();
        if (player == nullptr) return;
        SavedPlayerState* travels = FLSceneManager::PlayerStateBetweenScenes();
        if (travels == nullptr) {
            const LevelState level = Watch::level();
            if ((level != LevelState::Playing && level != LevelState::Finished) || player->_isDead()) return;
            HubPlayerStateSaver::SaveHubPlayerState();
            kept = true;
            return;
        }
        SavedPlayerState* same = SavedPlayerState::New();
        same->HealthSaved() = false;
        same->CurrentHealth() = travels->CurrentHealth();
        same->Wearables() = travels->Wearables();
        same->Pockets() = travels->Pockets();
        same->HoldingInHandLeft() = travels->HoldingInHandLeft();
        same->HoldingInHandRight() = travels->HoldingInHandRight();
        same->StatusEffects() = travels->StatusEffects();
        state_to_save_ = same;
        state_was_asked_ = false;
        HubPlayerStateSaver::SaveHubPlayerState();
        kept = state_was_asked_;
        // Else a player with nothing on him stands there now.
        if (!kept) HubPlayerStateSaver::ClearHubPlayerState();
    });
    state_to_save_.reset();
    COOP_INFO("scene: what my player carries is %s", kept ? "in the save of his hub too" : "NOT in the save of his hub");
    return kept;
}

SavedPlayerState* GamePort::state_to_save() {
    if (!state_to_save_ || COOP_MUT("nobody_at_the_results_has_anything")) return nullptr;
    state_was_asked_ = true;
    return state_to_save_.get();
}

void GamePort::take_out_of_the_hub() {
    safely("his things out of his own save", [&] {
        HubPlayerStateSaver::ClearHubPlayerState();
        COOP_INFO("scene: what my player carries is not in the save of his hub any more");
    });
}

void GamePort::settle_saves() { mod::session::settle_saves(); }

// ---- my player

void GamePort::lay_down(int deaths) {
    safely("he is out, and lies down", [&] {
        s_.body.lay_down();
        s_.body.open_hands();
    });
    bodies::lie_down(deaths);
}

void GamePort::leave_cards() {
    if (app::works("items")) return items::leave_cards();
    COOP_WARN("scene: \"items\" is off here, so my player's cards stay on him although he is out");
}

std::optional<Port::Haunt> GamePort::haunt() {
    std::optional<Haunt> me;
    safely("he walks about unseen", [&] {
        ::game::Player* player = rig();
        ::game::RaycastCharacterController* legs = player ? player->_characterController().get() : nullptr;
        if (!il2::alive(legs)) return;
        s_.body.haunt(app::frame().now, !s_.core.dark());
        const Pose feet = s_.feet();
        me = Haunt{.feet = feet.p,
                   .eyes = fast::position(player->_transHead()),
                   .yaw = local::player().yaw,
                   .on_his_feet = local::player().on_his_feet,
                   .teleports = legs->IsTeleporting_backing(),
                   .in_menu = ::game::Pause::_pauseCount() > 0,
                   .next = false,
                   .is_carried = s_.body.carrying()};
        if (::game::Input* input = ::game::Singleton_1<::game::Input*>::_instance(); il2::alive(input) && !me->in_menu)
            for (const auto hand : {::game::Input_XRHand::Left, ::game::Input_XRHand::Right}) me->next |= input->GetButtonDown(::game::Input_XRKeyCode::Secondary, hand);
    });
    return me;
}

std::optional<Port::Friend> GamePort::friend_of(rep::PeerId peer) {
    const bodies::RemotePlayer* he = peer == app::self() ? nullptr : bodies::other(peer);
    if (he == nullptr) return std::nullopt;
    const bool lives = he->life == bodies::Life::Alive;
    return Friend{.peer = peer, .lives = lives, .silent = he->silent, .can_be_joined = lives && he->here && !he->comes, .feet = he->feet, .eyes = he->eyes.p, .yaw = he->yaw};
}

bool GamePort::sees(Vec3 from, Vec3 to) {
    bool sees = true;
    safely("does he see him", [&] { sees = glue::sees(from, to); });
    return sees;
}

std::optional<Pose> GamePort::room_beside(Vec3 feet, Vec3 eyes, float yaw) {
    std::optional<Pose> place;
    safely("a place beside somebody", [&] { place = glue::room_beside(feet, eyes, yaw); });
    return place;
}

void GamePort::carry(const Pose& feet) {
    safely("bring him along", [&] { s_.body.carry(feet, app::frame().now); });
}

void GamePort::revive() {
    safely("on his feet again", [&] { s_.body.revive(); });
}
void GamePort::drop_everything() {
    safely("open his hands", [&] { s_.body.open_hands(); });
}
void GamePort::keep_dead(bool on) {
    safely("who takes care of the dead", [&] { s_.body.keep_dead(on); });
}

void GamePort::set_life(Life life, int deaths) {
    using To = bodies::Life;
    To to = To::Waiting;
    switch (life) {
        case Life::None:
        case Life::Waiting: break;
        case Life::Arriving: to = To::Arriving; break;
        case Life::Alive: to = To::Alive; break;
        case Life::Dead: to = To::Dead; break;
        case Life::Leaving: to = To::Leaving; break;
    }
    bodies::set_life(to, deaths);
}

run::Difficulty GamePort::own_difficulty() {
    safely("my difficulty", [&] {
        ::game::DifficultyManager* d = ::game::DifficultyManager::_instance();
        if (!il2::alive(d)) return;
        const auto now = d->GetCurrentDifficulty();
        difficulty_ = {i32(now.playerDamage), i32(now.enemyDamage), i32(now.powerupDuration)};
    });
    return difficulty_;
}

void GamePort::slow_down(float speed, float duration, float ease_in, float ease_out, float delay) {
    safely("slow motion", [&] {
        // With the delay it is a function that nobody else calls, so it goes past our own hook.
        if (auto* t = time_manager()) t->StartSlowdown(speed, duration, ease_in, ease_out, delay);
    });
}

// ---- the others

Life GamePort::life_of(rep::PeerId peer) {
    bodies::Life life;
    if (peer == app::self()) {
        life = bodies::my_life();
    } else {
        const bodies::RemotePlayer* other = bodies::other(peer);
        if (other == nullptr) return Life::None;
        life = other->life;
    }
    switch (life) {
        case bodies::Life::Waiting: return Life::Waiting;
        case bodies::Life::Arriving: return Life::Arriving;
        case bodies::Life::Alive: return Life::Alive;
        case bodies::Life::Dead: return Life::Dead;
        case bodies::Life::Leaving: return Life::Leaving;
    }
    return Life::None;
}

int GamePort::deaths_of(rep::PeerId peer) {
    const bodies::RemotePlayer* other = bodies::other(peer);
    return other ? other->deaths : 0;
}

u64 GamePort::lasting_id(rep::PeerId peer) { return mod::session::lasting_id(peer); }

std::optional<Pose> GamePort::tube_over(rep::PeerId peer) {
    std::optional<Pose> exit;
    const bodies::RemotePlayer* other = bodies::other(peer);
    // By his feet: the game hangs him there so that his head would be just below the opening, and lifts it by what his settings say after that.
    if (other && other->here) safely("the tube of a player", [&] { exit = s_.machines.exit_over(COOP_MUT("looks_above_his_eyes") ? other->eyes.p : other->feet); });
    return exit;
}

std::optional<Pose> GamePort::tube_at(const Pose& exit, bool beside) {
    std::optional<Pose> opening;
    safely("where a tube stands", [&] { opening = beside ? s_.machines.scenes_own_beside(exit.p) : s_.machines.exit_over(exit.p); });
    return opening;
}

bool GamePort::at_exit(rep::PeerId peer) {
    AtExit& known = at_exit_[peer];
    const double now = app::frame().now;
    if (known.looked >= 0 && now - known.looked < kLookAtExits) return known.is;
    known = {now, false};
    safely("who is at the exit", [&] {
        if (peer == app::self()) {
            known.is = rig() && s_.level.at_exit(s_.feet().p);
        } else if (const bodies::RemotePlayer* other = bodies::other(peer)) {
            known.is = other->life == bodies::Life::Alive && s_.level.at_exit(other->feet);
        }
    });
    return known.is;
}

letters::Name GamePort::name_of(rep::PeerId peer) {
    const net::Peer* p = mod::session::player(peer);
    return p ? p->called() : letters::Name{"Somebody"};
}

// ---- the mod

void GamePort::say(std::string_view title, std::string_view text) { app::toast(std::string(title).c_str(), std::string(text).c_str()); }
bool GamePort::has_read(std::string_view title, std::string_view text, bool briefly) { return app::has_read(std::string(title).c_str(), std::string(text).c_str(), briefly); }
bool GamePort::day_counts(i32 day) { return app::day_counts(day); }
bool GamePort::had_day(i32 day) { return app::had_day(day); }

void GamePort::leave_session(std::string_view why, bool his_doing, mod::session::Leave how) {
    COOP_WARN("scene: this machine leaves the session: %s", std::string(why).c_str());
    say("Co-op", why);
    mod::session::leave_like(how, his_doing ? std::string() : std::string(why));
}

void GamePort::open_session() { mod::session::host(); }
const mod::Note* GamePort::noted() { return mod::session::noted(); }
void GamePort::note(mod::Note run) { mod::session::note(std::move(run)); }
void GamePort::forget_run(u64 run) { mod::session::forget(run); }
const std::vector<u8>* GamePort::kept() { return mod::session::kept(); }
void GamePort::keep(std::vector<u8> runs) { mod::session::keep(std::move(runs)); }
void GamePort::plays(u64 run) { mod::session::plays(run); }
u64 GamePort::joined_for() { return mod::session::joined_for(); }

bool GamePort::offline() const { return mod::session::offline(); }
bool GamePort::may_come_back() const { return mod::session::state() == mod::session::State::Reconnecting; }

}  // namespace coop::scene::glue
