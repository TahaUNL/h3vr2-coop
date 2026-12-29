// The stores as a feature of the mod: the core, the game behind its port, and four places of the game's code.
#include "gen/Footlong/Audio.hpp"
#include "gen/Footlong/Interactable.hpp"
#include "gen/Footlong/Singleton_1.hpp"
#include "gen/Footlong/Store.hpp"
#include "gen/Footlong/StoreBox.hpp"
#include "gen/Footlong/StoreCheckOut.hpp"
#include "gen/Footlong/StoreCheckOut_Scan_d32.hpp"
#include "gen/Footlong/StoreCheckOut_Type.hpp"
#include "gen/Footlong/StoreManager.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.PhysicsModule/Rigidbody.hpp"
#include "il2/il2.hpp"

#include <algorithm>
#include <string>
#include <vector>

#include "base/log.hpp"
#include "base/mutation.hpp"
#include "game/items/items.hpp"
#include "game/scene/scene.hpp"
#include "game/schema.hpp"
#include "game/stores/core.hpp"
#include "game/stores/glue/shops.hpp"
#include "game/stores/stores.hpp"
#include "mod/module.hpp"
#include "mod/session.hpp"
#include "mod/work.hpp"
#include "rep/replicator.hpp"

namespace coop::stores {

namespace g = ::game;
namespace app = mod::app;
using il2::alive;
using il2::Flow;
using il2::Hook;

namespace {

class StoresModule;
StoresModule* g_module = nullptr;

bool with_others() { return app::role() != app::Role::None; }

class StoresModule final : public mod::Module {
public:
    StoresModule() : Module("stores", {game::kRun}) { g_module = this; }
    ~StoresModule() override { g_module = nullptr; }

    void install() override;

    // ---- life
    void session_started() override { core.session_started(app::registry(), app::is_host()); }
    void session_ended() override {
        core.session_ended(mod::session::in_a_game());
        waiting_.clear();
        if (COOP_MUT("the_beam_is_forgotten_with_the_session")) tills_.clear(), named_.clear();
    }
    void world_opened() override { core.world_opened(); }
    void resynced() override { core.resynced(); }
    void state_changed(rep::Entity& e, rep::FieldId) override { core.state_changed(e); }
    void scene_leaving() override {
        const bool stands = app::scene_stands();
        core.scene_leaving(stands);
        shops.forget();
        if (!stands) tills_.clear(), named_.clear();
        waiting_.clear();
        mod::work::cancel(job_);
    }
    /// His own goods come in the frames after the end of a session.
    bool can_rest(bool between) override { return between || core.at_rest(); }

    void update(const mod::Frame& frame) override {
        Moment m;
        m.now = frame.now;
        m.black = frame.black;
        m.built = scene::built();
        m.here = scene::world_here();
        m.in_world = with_others() && app::in_world();
        m.items = app::works("items");
        m.coming_back = mod::session::state() == mod::session::State::Reconnecting;
        core.update(m);
        if (core.fills() && !mod::work::pending(job_)) job_ = mod::work::add(feature, "put goods on the shelves", 0, [this] { return core.work(); }, mod::work::Lives::Game);
        look_after_the_boxes();
    }

    /// See stores.hpp.
    void comes_to_me(g::GameObject* object, bool by_itself);

    void numbers(std::string& line) override {
        for (int n = 1; n <= shops.count(); n++) line += (n > 1 ? ", " : "") + std::to_string(n) + (core.common(n) ? " common" : std::string(" ") + Core::name_of(core.is(n)));
    }

    Shops shops;
    Core core{shops};

private:
    void before_start(g::Store*, Flow<void>&);
    void before_reading(g::StoreCheckOut*, g::StoreBox*, Flow<bool>&);
    void before_step(g::StoreCheckOut_Scan_d32*, Flow<bool>&);
    void look_after_the_boxes();
    Tills::Look look_at(u32 thing);
    bool in_a_beam(g::StoreBox*);
    /// The game's own answer.
    bool reads(g::StoreCheckOut* till, g::StoreBox* box) {
        struct Asks {
            bool& on;
            explicit Asks(bool& one) : on(one) { on = true; }
            ~Asks() { on = false; }
        } asks(asks_);
        return till->IsScanningBarCode(box);
    }
    /// 0: no counter has to leave it alone.
    u32 name_of(g::StoreBox* box) const {
        for (const Named& one : named_)
            if (one.box.get() == box) return one.thing;
        return 0;
    }

    // What nobody has brought to a counter stays unpaid when the session ends, and when the stores are switched off too. So this has a feature of its own, which goes on.
    Patient beam_;
    Tills tills_;
    struct Named {
        u32 thing;
        il2::Handle<g::StoreBox> box;
    };
    std::vector<Named> named_;  // what the tills have a note about
    u32 last_name_ = 0;
    bool asks_ = false;
    struct Waiting {
        il2::Handle<g::StoreCheckOut_Scan_d32> scan;
        double since;
    };
    std::vector<Waiting> waiting_;
    mod::JobId job_ = 0;
};

/// There for the eyes, and for a scanner. What somebody else has in his hand is switched off.
bool there(g::StoreBox* box) { return alive(box) && il2::fast::active_in_hierarchy(box->get_gameObject()); }

void StoresModule::install() {
    Hook<g::Store::M::Start>::before(feature, [this](g::Store* store, Flow<void>& flow) { before_start(store, flow); });
    Hook<g::StoreManager::M::SaveStore>::before(feature, [this](g::StoreManager*, g::Store* store, Flow<void>& flow) {
        if (const int n = alive(store) ? shops.number(store) : 0; n && !core.may_save(n)) flow.skip();
    });
    Hook<g::StoreCheckOut::M::IsScanningBarCode>::before(beam_, [this](g::StoreCheckOut* till, g::StoreBox* box, Flow<bool>& flow) { before_reading(till, box, flow); });
    Hook<g::StoreCheckOut_Scan_d32::M::MoveNext>::before(feature, [this](g::StoreCheckOut_Scan_d32* scan, Flow<bool>& flow) { before_step(scan, flow); });
}

void StoresModule::before_start(g::Store* store, Flow<void>& flow) {
    if (shops.starts()) return;
    if (const int n = shops.number(store); n && core.hold_back(n, app::is_client())) flow.skip();
}

/// For the counter in every frame and for each box that is near it; for the scanner in a hand once, when its trigger is pulled.
void StoresModule::before_reading(g::StoreCheckOut* till, g::StoreBox* box, Flow<bool>& flow) {
    if (asks_ || (COOP_MUT("the_beam_goes_off_with_the_stores") && !feature.on())) return;
    const bool here = there(box) || COOP_MUT("gone_boxes_are_scanned");
    // The game itself never has one that is gone. It would throw in every frame.
    if (!here) return flow.skip(false);
    if (till->type() != g::StoreCheckOut_Type::Static) return;
    if (name_of(box)) look_after_the_boxes();  // there is no other frame for it when the stores are off
    const Tills::Box one{name_of(box), here, !with_others() || items::mine(box->get_gameObject())};
    if (tills_.counter_reads(one) == Tills::Answer::No) flow.skip(false);
}

void StoresModule::comes_to_me(g::GameObject* object, bool by_itself) {
    g::StoreBox* box = alive(object) ? il2::get_component<g::StoreBox>(object) : nullptr;
    if (!alive(box)) return;
    u32 thing = name_of(box);
    if (!thing) named_.push_back({thing = ++last_name_, box});
    tills_.comes(thing, by_itself, app::frame().now);
}

void StoresModule::look_after_the_boxes() {
    if (tills_.empty()) return;
    tills_.update(app::frame().now, [&](u32 thing) { return look_at(thing); });
    std::erase_if(named_, [&](const Named& one) { return !tills_.noted(one.thing); });
}

Tills::Look StoresModule::look_at(u32 thing) {
    const auto named = std::find_if(named_.begin(), named_.end(), [&](const Named& one) { return one.thing == thing; });
    g::StoreBox* box = named != named_.end() ? named->box.live() : nullptr;
    Tills::Look look;
    if (!alive(box) || box->purchased()) {
        look.gone = true;
        return look;
    }
    g::Interactable* grip = box->boxInteractable();
    g::Rigidbody* body = il2::get_component<g::Rigidbody>(box);
    look.held = alive(grip) && grip->get_IsBeingHeld();
    look.lies = !alive(body) || body->IsSleeping();
    look.in_the_beam = in_a_beam(box);
    return look;
}

bool StoresModule::in_a_beam(g::StoreBox* box) {
    if (!there(box)) return false;
    bool yes = false;
    shops.each_scanner(shops.number(box->store()), [&](g::StoreCheckOut* till) { yes = yes || (till->type() == g::StoreCheckOut_Type::Static && reads(till, box)); });
    return yes;
}

/// Its first step: the beam goes on for a fifth of a second. Its second one: money, SOLD and a word of thanks, or the sound of an error.
void StoresModule::before_step(g::StoreCheckOut_Scan_d32* scan, Flow<bool>& flow) {
    const i32 step = scan->_1_state();
    g::StoreBox* box = scan->box();
    if (step == 0 && with_others() && there(box)) {
        COOP_DEBUG("stores: %u is scanned", items::entity_of(box->get_gameObject()));
        items::secure(box->get_gameObject());
    }
    if (step != 1) return;
    const auto waits = std::find_if(waiting_.begin(), waiting_.end(), [&](const Waiting& w) { return w.scan.get() == scan; });
    const double now = app::frame().now;
    const auto secure = [&] { return !with_others() || items::secure(box->get_gameObject()); };
    const Tills::End end = Tills::end_of_scan(there(box), alive(box) && box->purchased(), waits == waiting_.end() ? 0 : now - waits->since, secure);
    if (end == Tills::End::Waits) {
        if (waits == waiting_.end()) waiting_.push_back({scan, now});
        scan->_2_current() = nullptr;  // until the next frame
        return flow.skip(true);
    }
    if (waits != waiting_.end()) waiting_.erase(waits);
    if (end == Tills::End::Pays) return;
    g::StoreCheckOut* till = scan->_4_this();
    till->scanning() = false;
    if (g::Audio* audio = g::Singleton_1<g::Audio*>::_instance(); alive(audio)) audio->PlaySound(till->errorSound(), till->get_transform());
    flow.skip(false);
}

StoresModule* working() { return g_module && g_module->feature.on() ? g_module : nullptr; }

}  // namespace

// ---- stores.hpp

std::unique_ptr<mod::Module> make_module() { return std::make_unique<StoresModule>(); }

int number(g::Store* store) { return g_module ? g_module->shops.number(store) : 0; }
g::Store* store(int n) { return g_module ? g_module->shops.store(n) : nullptr; }

bool common(int n) {
    StoresModule* m = with_others() ? working() : nullptr;
    return m && m->core.common(n);
}

bool shut(int n) { return g_module && with_others() && g_module->shops.store(n) && !g_module->shops.stands_open(n); }

bool shut_at(Vec3 p) {
    for (int n = 1; g_module && n <= g_module->shops.count(); n++)
        if (shut(n) && g_module->shops.inside(n, p)) return true;
    return false;
}

bool unknown_merchant_near(rep::PeerId guest, Vec3 at, float within) {
    if (!g_module || !app::is_host()) return false;
    for (int n = 1; n <= g_module->shops.count(); n++)
        if (const std::string flag = g_module->shops.merchant_near(n, at, within); !flag.empty() && scene::has_not_found(guest, flag)) return true;
    return false;
}

int price_here(int n, int price) { return g_module ? g_module->shops.price(n, price) : price; }

void comes_to_me(g::GameObject* box, bool by_itself) {
    if (g_module) g_module->comes_to_me(box, by_itself);
}

}  // namespace coop::stores
