#include "gen/Footlong.Content.Definitions/ItemDef.hpp"
#include "gen/Footlong.Content.System/ExternalReference.hpp"
#include "gen/Footlong.Save/ISaveDataScope.hpp"
#include "gen/Footlong.Save/SaveDataScope.hpp"
#include "gen/Footlong/App.hpp"
#include "gen/Footlong/CHIP.hpp"
#include "gen/Footlong/CHIPSocket.hpp"
#include "gen/Footlong/ChipR.hpp"
#include "gen/Footlong/CompoundObjectState.hpp"
#include "gen/Footlong/ConfiguR.hpp"
#include "gen/Footlong/ConfiguR_InitializationState.hpp"
#include "gen/Footlong/ConfiguR_InputData.hpp"
#include "gen/Footlong/DetachablePlugSocket.hpp"
#include "gen/Footlong/ItemSpawner.hpp"
#include "gen/Footlong/ItemSpawner_ItemSpawnerState.hpp"
#include "gen/Footlong/ItemSpawner_VaultAppState.hpp"
#include "gen/Footlong/ItemSpawner_VaultFileType.hpp"
#include "gen/Footlong/Port_SynthCoil.hpp"
#include "gen/Footlong/RecyclR.hpp"
#include "gen/Footlong/ResourcePooper.hpp"
#include "gen/Footlong/SaveManager.hpp"
#include "gen/Footlong/SavedPlayerState_SavedWearableSlot.hpp"
#include "gen/Footlong/SavedSceneState.hpp"
#include "gen/Footlong/UpgradeModal.hpp"
#include "gen/Footlong/UploadPanel.hpp"
#include "gen/Footlong/VaultSystem.hpp"
#include "gen/Footlong/VendOS.hpp"
#include "gen/Footlong/VendOS_AppState.hpp"
#include "gen/Footlong/VendOS_NavigateDelegate.hpp"
#include "gen/Footlong/VendOS_VendOsSaveData.hpp"
#include "gen/Footlong/Vendo.hpp"
#include "gen/Footlong/VendoObjectSensor.hpp"
#include "gen/Footlong/VendoObjectSensor_SensedObjectsChangedDelegate.hpp"
#include "gen/Footlong/VirtualRigidbody.hpp"
#include "gen/UnityEngine.CoreModule/Coroutine.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.PhysicsModule/Collider.hpp"
#include "gen/UnityEngine.PhysicsModule/Physics.hpp"
#include "gen/UnityEngine.PhysicsModule/QueryTriggerInteraction.hpp"
#include "gen/UnityEngine.PhysicsModule/Rigidbody.hpp"
#include "gen/UnityEngine.UI/Button.hpp"
#include "gen/UnityEngine.UIModule/CanvasGroup.hpp"
#include "gen/mscorlib/Stack_1.hpp"

#include "game/world/glue/vending.hpp"

#include <algorithm>
#include <string>
#include <utility>

#include "base/hash.hpp"
#include "base/letters.hpp"
#include "game/content.hpp"
#include "game/puppet/puppet.hpp"
#include "game/scene/scene.hpp"
#include "game/world/core.hpp"
#include "game/world/vending.hpp"
#include "mod/module.hpp"
#include "mod/session.hpp"

namespace coop::world::glue {

namespace g = ::game;

namespace {

constexpr double kShut = 0.35;     // seconds: the finger is on its way to a button that is not there any more
constexpr double kPaying = 3;      // seconds that a screen waits for an upgrade: a quarter of one, longer in slow motion
constexpr float kKeep = 0.1f;      // seconds of the game that lid and tray stay where they are told to be. Told in every frame
constexpr double kAfterwards = 2;  // seconds
constexpr double kTells = 0.25;    // seconds. Lid and tray are on their way for longer

/// The apps of a screen as it numbers them itself, which it does when somebody stands there for the first time.
std::vector<g::App*> apps_of(g::VendOS* screen) {
    std::vector<g::App*> all;
    if (auto* known = screen->_allApps().get(); known && known->size() > 0) {
        for (g::App* app : *known) all.push_back(app);
        return all;
    }
    g::Transform* container = screen->_appContainer();
    for (int i = 0, n = il2::fast::child_count(container); i < n; i++)
        if (auto* app = il2::get_component<g::App>(il2::fast::child(container, i)); app && app->get_enabled()) all.push_back(app);
    return all;
}

int number_in(g::VendOS* screen, g::App* app) {
    auto* all = screen->_allApps().get();
    for (int i = 0, n = all && app ? int(all->size()) : 0; i < n; i++)
        if ((*all)[i] == app) return i;
    return -1;
}

int last_on_the_way(g::VendOS* screen) {
    auto* way = screen->_historyBackward().get();
    if (!way || way->_size() == 0) return -1;
    g::VendOS_AppState* page = (*way->_array())[way->_size() - 1];
    return page ? number_in(screen, page->App_backing()) : -1;
}

template <class T>
bool off(T* part) {
    return !il2::fast::active_in_hierarchy(part->get_gameObject());
}

/// The page of a file of his vault. One that is gone makes the page throw.
bool file_is_there(g::ItemSpawner_VaultAppState* page) {
    il2::String* name = page->FileName_backing();
    if (!name || name->size() == 0) return true;  // the list of all
    switch (page->FileType_backing()) {
        case g::ItemSpawner_VaultFileType::Loadout: {
            auto* saved = g::VaultSystem::GetSavedLoadout(name);
            return saved && saved->size() > 0;
        }
        case g::ItemSpawner_VaultFileType::Object: {
            auto* saved = g::VaultSystem::GetSavedObject(name);
            return saved && saved->Objects() && saved->Objects()->size() > 0;
        }
        default: return g::VaultSystem::GetSavedScene(name) != nullptr;
    }
}

g::ItemSpawner_VaultAppState* vault_page(g::VendOS* screen) {
    g::VendOS_AppState* page = screen->_currentState();
    return page ? il2::try_cast<g::ItemSpawner_VaultAppState>(reinterpret_cast<il2::Object*>(page->State_backing().get())) : nullptr;
}

/// The bodies of players are figures with colliders, and one stands close to such a machine.
bool counts(g::VirtualRigidbody* body) {
    if (!il2::alive(body)) return false;
    const puppet::Puppet* figure = puppet::Puppet::of(body);
    return !figure || figure->spec().role != puppet::Role::Player || COOP_MUT("friends_hold_the_tray");
}

}  // namespace

// ---- which there are

void VendingMachines::scene_stands() {
    machines_.clear();
    for (size_t i = 0; i < things_.all().size(); i++) {
        Thing& t = things_.all()[i];
        if (t.cls != Class::VendingMachine) continue;
        run(parts_.vending, "look at a vending machine", [&] {
            auto* v = static_cast<g::Vendo*>(t.it.get());
            g::VendOS* screen = il2::alive(v) ? v->_vendOS().get() : nullptr;
            if (!il2::alive(screen)) return;
            Machine m;
            m.number = int(i);
            m.it = v;
            m.screen = screen;
            m.panel = screen->get_gameObject();
            const std::vector<g::App*> all = apps_of(screen);
            for (size_t k = 0; k < all.size(); k++) {
                if (auto* shop = il2::try_cast<g::ItemSpawner>(all[k])) {
                    m.apps.shop = int(k);
                    m.shop = shop;
                }
                if (il2::is<g::RecyclR>(all[k])) m.apps.recycler = int(k);
                if (auto* settings = il2::try_cast<g::ConfiguR>(all[k])) m.settings = settings;
                if (auto* chips = il2::try_cast<g::ChipR>(all[k])) m.chips = chips;
            }
            m.upgrade = il2::get_component_in_children<g::UpgradeModal>(screen, true);
            m.on = on(m);
            m.inside = what_is_inside(v);
            machines_.push_back(std::move(m));
        });
    }
}

VendingMachines::Machine* VendingMachines::get(int number) {
    for (Machine& m : machines_)
        if (m.number == number) return m.it.live() && m.screen.live() ? &m : nullptr;
    return nullptr;
}

const VendingMachines::Machine* VendingMachines::find(const g::Vendo* machine) const {
    for (const Machine& m : machines_)
        if (m.it.get() == machine) return &m;
    return nullptr;
}

int VendingMachines::number_of(const g::Vendo* machine) const {
    const Machine* m = find(machine);
    return m ? m->number : -1;
}

int VendingMachines::number_of(g::ItemSpawner* shop) const {
    for (const Machine& m : machines_)
        if (m.shop.get() == shop) return m.number;
    return -1;
}

VendingPort::Apps VendingMachines::apps(int number) {
    const Machine* m = get(number);
    return m ? m->apps : VendingPort::Apps{};
}

bool VendingMachines::on(const Machine& m) {
    g::GameObject* panel = m.panel.live();
    return panel && il2::fast::active_in_hierarchy(panel);
}

// ---- the end

void VendingMachines::session_ended() {
    after_ = now_ + kAfterwards;
    tells_ = 0;
    for (Machine& m : machines_) {
        let_press(m);
        m.lid = m.tray = m.common = false;  // from here on the game moves them
        run(parts_.vending, "a vending machine without the others", [&] {
            m.put.reset();
            if (m.it.live() && m.settings.live()) mend_settings(m);
        });
    }
}

void VendingMachines::forget() {
    session_ended();
    machines_.clear();
    after_ = 0;
}

// ---- once in every frame

void VendingMachines::update(double now, bool shared, const std::function<void(int)>& woken) {
    now_ = now;
    for (Machine& m : machines_) {
        if (m.shut_until > 0 && now >= m.shut_until) let_press(m);
        run(parts_.vending, "a vending machine", [&] {
            if (!m.it.live() || !m.screen.live()) return;
            if (shared) tend(m, now, woken);
            else m.on = on(m);
            if (shared || now < after_) mend_chips(m);
        });
    }
}

void VendingMachines::tend(Machine& m, double now, const std::function<void(int)>& woken) {
    g::VendOS* s = m.screen.get();
    // Where he has gone himself is his own page, also when it is one that somebody else has opened before.
    if (m.put.get() && m.put.get() != s->_currentState().get()) m.put.reset();
    mend_upgrade(m, now);
    mend_settings(m);
    const bool was = std::exchange(m.on, on(m));
    if (!m.on) {
        if (was) m.inside = what_is_inside(m.it.get());
        return;
    }
    forget_what_is_gone(m.it->_recycleChuteSensor());
    forget_what_is_gone(m.it->_spawnShelfSensor());
    if (!was) {
        woken(m.number);
        m.old |= m.inside != what_is_inside(m.it.get());
        // It reads the CHIPs and shows an upload bit by bit. Both have ended with the screen, and would stand still where they were.
        if (g::ChipR* page = m.chips.live(); page && s->_currentlyOpenedApp().get() == page && !COOP_MUT("what_was_cut_stands_still")) {
            m.old = true;
            page->_uploadPanel()->StopUpload();
        }
        return;
    }
    // What is open now is there to stay: the screen has had a frame to follow the others.
    if (!s->_currentState()) return;
    mend_vault(m);
    if (m.old && !shows_an_upload(m)) renew(m);
    if (m.settings.live() && s->_currentlyOpenedApp().get() == m.settings.get() && m.settings->_initializationState() == g::ConfiguR_InitializationState::Uninitialized) {
        s->_currentlyOpenedApp() = nullptr;  // else it would not open what is open
        s->ApplyCurrentAppState();
    }
}

/// What somebody else throws away or takes back can be destroyed here while a page still reads the list of it: the sensors look ten
/// times a second. So the list goes on without it, and the pages hear of that as when a sensor has found it out: it will not any more.
void VendingMachines::forget_what_is_gone(g::VendoObjectSensor* sensor) {
    using Things = il2::List<il2::Array<g::VirtualRigidbody*>*>;
    Things* list = il2::alive(sensor) ? sensor->_lastSensedObjects().get() : nullptr;
    if (!list || COOP_MUT("pages_read_what_is_gone")) return;
    const auto whole = [](il2::Array<g::VirtualRigidbody*>* thing) { return std::all_of(thing->begin(), thing->end(), [](g::VirtualRigidbody* body) { return il2::alive(body); }); };
    int gone = 0;
    for (il2::Array<g::VirtualRigidbody*>* thing : *list) gone += !whole(thing);
    if (gone == 0) return;
    Things* rest = Things::New();
    for (il2::Array<g::VirtualRigidbody*>* thing : *list)
        if (whole(thing)) rest->Add(thing);  // what is left of the others it finds again
    sensor->_lastSensedObjects() = rest;
    if (auto* told = sensor->SensedObjectsChanged().get(); told && !COOP_MUT("nobody_hears_what_is_gone")) told->Invoke(rest);
}

/// The window was closed while it paid. It is paid, and the window waits for ever for the end of that: it would sell nothing more.
void VendingMachines::mend_upgrade(Machine& m, double now) {
    g::UpgradeModal* window = m.upgrade.live();
    if (!window || !window->_upgradeCoroutine()) {
        m.paying_since = -1;
    } else if (!off(window)) {
        if (m.paying_since < 0) m.paying_since = now;
    } else if (!COOP_MUT("upgrades_are_cut")) {
        window->_upgradeCoroutine() = nullptr;
    }
}

/// This page builds itself once, one control in a frame. Closed before the end it would stay half built for good.
void VendingMachines::mend_settings(Machine& m) {
    g::ConfiguR* page = m.settings.live();
    if (!page || page->_initializationState() != g::ConfiguR_InitializationState::Initializing || !off(page) || COOP_MUT("cut_settings_stay_dead")) return;
    for (auto [name, button] : *page->_tabs())
        if (il2::alive(button)) il2::destroy(button->get_gameObject());
    for (auto [name, controls] : *page->_tabInputs())
        for (g::GameObject* control : *controls)
            if (il2::alive(control)) il2::destroy(control);
    page->_tabs()->Clear();
    page->_tabInputs()->Clear();
    page->_inputs()->Clear();
    page->_initializationState() = g::ConfiguR_InitializationState::Uninitialized;
}

/// A CHIP of somebody who has gone: nobody has pulled it out, so the machine still offers what was on it.
void VendingMachines::mend_chips(Machine& m) {
    g::Vendo* v = m.it.get();
    bool dead = false;
    for (g::CHIPSocket* socket : *v->_chipSockets()) {
        if (!il2::alive(socket) || !socket->_currentChip().get() || il2::alive(socket->_currentChip().get())) continue;
        socket->_currentChip() = nullptr;
        dead = true;
    }
    if (dead && !COOP_MUT("dead_chips_stay")) v->UpdateChips(false);
}

/// Opening the shop shows its armory, also when the page belongs to the vault. Without others nobody comes back to such a page.
void VendingMachines::mend_vault(Machine& m) {
    g::ItemSpawner* shop = m.shop.live();
    g::VendOS* s = m.screen.get();
    if (!shop || s->_currentlyOpenedApp().get() != shop || shop->_state() != g::ItemSpawner_ItemSpawnerState::Armory || COOP_MUT("the_vault_comes_back_empty")) return;
    g::ItemSpawner_VaultAppState* page = vault_page(s);
    if (!page) return;
    if (file_is_there(page)) {
        shop->set_State(g::ItemSpawner_ItemSpawnerState::Vault);
        shop->Refresh();
        return;
    }
    s->_currentState()->State_backing() = nullptr;
    shop->Refresh();
    if (auto* told = s->Navigated().get()) told->Invoke(nullptr, s->_currentState());
}

u64 VendingMachines::what_is_inside(g::Vendo* v) {
    Digest d;
    if (auto* chips = v->AttachedCHIPs_backing().get())
        for (g::CHIP* chip : *chips) d.add(u64(reinterpret_cast<uintptr_t>(il2::alive(chip) ? chip : nullptr)));
    g::Port_SynthCoil* port = v->_synthCoilPort();
    d.add(u64(il2::alive(port) && il2::alive(port->socket().get()) && port->socket()->hasPlug()));
    return d.value();
}

/// To make its page again would end that.
bool VendingMachines::shows_an_upload(const Machine& m) {
    g::ChipR* page = m.chips.live();
    return page && !off(page->_uploadPanel().get());
}

/// The page that is open, made again with what is true now.
void VendingMachines::renew(Machine& m) {
    m.old = false;
    g::App* open = m.screen->_currentlyOpenedApp();
    if (COOP_MUT("old_chips_are_shown")) return;
    if (g::ChipR* page = m.chips.live(); page && open == page) {
        page->UpdateSockets();
    } else if (g::ItemSpawner* shop = m.shop.live(); shop && open == shop) {
        shop->Refresh();
    }
}

// ---- the app

int VendingMachines::open_app(g::Vendo* machine) {
    g::VendOS* screen = machine->_vendOS();
    return il2::alive(screen) ? std::max(number_in(screen, screen->_currentlyOpenedApp()), 0) : 0;
}

Applied VendingMachines::open(int number, int app) {
    Machine* m = get(number);
    if (!m) return Applied::Never;
    Applied a = Applied::Failed;
    run(parts_.vending, "open an app for all", [&] {
        g::VendOS* s = m->screen.get();
        if (!on(*m) && !COOP_MUT("sleeping_screens_are_opened")) return void(a = Applied::Asleep);
        if (!s->_currentState()) return void(a = Applied::Later);  // it begins in this frame
        auto& all = *s->_allApps();
        if (app >= int(all.size())) {
            COOP_WARN("world: another player has opened app %d of a vending machine, which has only %d here", app, int(all.size()));
            return void(a = Applied::Never);
        }
        // My player has paid for an upgrade. He sees it done.
        if (m->paying_since >= 0 && now_ - m->paying_since < kPaying && !COOP_MUT("upgrades_are_cut")) return void(a = Applied::Later);
        g::App* wanted = all[app];
        if (!wanted->get_Unlocked()) return void(a = Applied::Later);
        a = Applied::Done;
        const bool mine = m->put.get() != s->_currentState().get();
        const Turn turn = turn_to(app, number_in(s, s->_currentlyOpenedApp()), mine, last_on_the_way(s));
        if (turn == Turn::Stay) return;
        shut(*m);
        m->old = false;  // what opens now is made now
        if (COOP_MUT("a_friends_home_clears_my_way") && app == 0) return s->NavigateHome();
        if (turn == Turn::Return) {
            go_back(*m);
            return mend_vault(*m);
        }
        if (turn == Turn::Instead) s->_currentState() = s->_historyBackward()->Pop();
        // Also when the page fails to build itself: it is open then.
        struct Put {
            Machine& m;
            const g::VendOS_AppState* before = m.screen->_currentState();
            ~Put() {
                if (g::VendOS_AppState* now = m.screen->_currentState(); now != before) m.put = now;
            }
        } const put{*m};
        s->NavigateAppState(wanted, nullptr);
    });
    return a;
}

/// As the game goes back, but nothing is left ahead: what somebody else has opened is not on my player's way.
void VendingMachines::go_back(Machine& m) {
    g::VendOS* s = m.screen.get();
    g::VendOS_AppState* from = s->_currentState();
    g::VendOS_AppState* to = s->_historyBackward()->Pop();
    if (auto* page = il2::try_cast<g::ItemSpawner_VaultAppState>(reinterpret_cast<il2::Object*>(to->State_backing().get())); page && !file_is_there(page)) to->State_backing() = nullptr;
    s->_historyForward()->Clear();
    s->_currentState() = to;
    m.put.reset();
    s->ApplyCurrentAppState();
    if (auto* told = s->Navigated().get()) told->Invoke(from, to);
}

/// A press that is on its way would hit what my player has not seen yet: "Recycle" destroys with one.
void VendingMachines::shut(Machine& m) {
    g::CanvasGroup* pages = m.screen->_appCanvasGroup();
    if (!il2::alive(pages) || COOP_MUT("presses_hit_the_new_page")) return;
    pages->set_blocksRaycasts(false);
    m.shut_until = now_ + kShut;
}

void VendingMachines::let_press(Machine& m) {
    if (m.shut_until == 0) return;
    // This guard is never switched off.
    run(parts_.presses, "take presses again", [&] {
        g::VendOS* s = m.screen.live();
        g::CanvasGroup* pages = s ? s->_appCanvasGroup().get() : nullptr;
        if (il2::alive(pages)) pages->set_blocksRaycasts(true);
        m.shut_until = 0;
    });
}

// ---- lid and tray

bool VendingMachines::look_into(g::Component* sensor, Sensed& last) {
    if (!il2::alive(sensor)) return false;
    auto* list = static_cast<g::VendoObjectSensor*>(sensor)->_lastSensedObjects().get();
    if (list == last.list) return last.something;
    last = {list, false};
    if (!list) return false;
    for (il2::Array<g::VirtualRigidbody*>* thing : *list)
        for (g::VirtualRigidbody* body : *thing) last.something |= counts(body);
    return last.something;
}

bool VendingMachines::look(int number, VendingPort::Machine& out) {
    Machine* m = get(number);
    if (!m) return false;
    return run(parts_.vending, "what a vending machine is needed for", [&] {
        g::Vendo* v = m->it.get();
        g::ResourcePooper* cubes = v->_pooper();
        // On their way the sensors come past what sits in the machine. The game asks them when they stand still.
        // (Who is out until the next level looks on beside a friend. His screen shines for him, and nobody stands there.)
        out = {.on = on(*m) && (!scene::ghost() || COOP_MUT("a_watcher_holds_the_lid")),
               .lid_open = v->_recycleChuteOpened() && !v->_recycleChuteOpeningOrClosing(),
               .tray_out = v->_spawnShelfExtended() && !v->_spawnShelfExtendingOrRetracting(),
               .in_the_chute = look_into(v->_recycleChuteSensor(), m->in_the_chute),
               .on_the_tray = look_into(v->_spawnShelfSensor(), m->on_the_tray),
               .cubes = il2::alive(cubes) && cubes->IsPooping_backing()};
    });
}

void VendingMachines::move(g::Vendo* v, bool lid, bool tray) {
    const auto tell = [](g::BoolTimer& timer, bool wanted) {
        timer.resetTime = wanted ? (timer.unscaledtime ? il2::fast::unscaled_time() : il2::fast::time()) + kKeep : 0;
    };
    tell(v->shouldRecycleChuteOpen(), lid);
    tell(v->shouldSpawnShelfExtend(), tray);
    // Before it closes them it asks its own sensors. What they find on this machine alone does not count.
    struct Blind {
        g::VendoObjectSensor* sensor;
        il2::List<il2::Array<g::VirtualRigidbody*>*>* found;
        explicit Blind(g::VendoObjectSensor* s) : sensor(s), found(il2::alive(s) ? s->_lastSensedObjects().get() : nullptr) {
            if (found) sensor->_lastSensedObjects() = nullptr;
        }
        ~Blind() {
            if (found) sensor->_lastSensedObjects() = found;
        }
        Blind(const Blind&) = delete;
        Blind& operator=(const Blind&) = delete;
    };
    const Blind chute(v->_recycleChuteSensor()), shelf(v->_spawnShelfSensor());
    il2::Hook<g::Vendo::M::UpdateShelfAndChute>::original(v);
}

/// What has come to rest sleeps, and the engine lets it sleep on when the floor is drawn away from under it: it would hang in the air, as it does alone. The tray goes in
/// below gloves, targets and closed containers, which the sensors of the game do not see.
void VendingMachines::let_fall(int number) {
    Machine* m = get(number);
    if (!m) return;
    g::Vendo* v = m->it.get();
    const bool goes_in = v->_spawnShelfExtendingOrRetracting() && !v->_spawnShelfExtended();
    if (!goes_in && !m->goes_in) return;
    const bool begins = goes_in && !m->goes_in;
    m->goes_in = goes_in;
    if (begins) m->on_it.clear();
    if (begins && il2::alive(v->_spawnShelfSensor().get()) && !COOP_MUT("things_hang_in_the_air")) {
        // The box in which the game looks for them (VendoObjectSensor.SenseObjects). It goes in with the tray, so this comes first.
        for (g::Transform* box : *v->_spawnShelfSensor()->_senseVolumes()) {
            if (!il2::alive(box)) continue;
            for (g::Collider* c : *g::Physics::OverlapBox(il2::fast::position(box), box->get_localScale() * 0.5f, il2::fast::rotation(box), -1, g::QueryTriggerInteraction::Ignore)) {
                g::Rigidbody* body = c->get_attachedRigidbody();
                // What somebody else moves is on rails here. It falls at his place.
                if (il2::alive(body) && !il2::fast::kinematic(body)) m->on_it.emplace_back(body);
            }
        }
    }
    // Until the tray is in: what lies far back has its floor longest, and could fall asleep once more.
    for (const auto& one : m->on_it)
        if (g::Rigidbody* body = one.live()) body->WakeUp();
    if (!goes_in) m->on_it.clear();
}

void VendingMachines::tell_whose_they_are(const World& core) {
    if (now_ < tells_) return;
    tells_ = now_ + kTells;
    for (Machine& m : machines_) {
        const bool common = parts_.vending.feature.on() && core.vending_shared(m.number);
        const bool changes = common != std::exchange(m.common, common);
        if (common && !changes) continue;
        g::Vendo* v = m.it.live();
        if (!v) continue;
        const bool lid = v->_recycleChuteOpened(), tray = v->_spawnShelfExtended();
        const bool moves = lid != m.own_lid || tray != m.own_tray;
        m.own_lid = lid, m.own_tray = tray;
        if (!changes && !moves) continue;
        const Vec3 at = core.props().thing(m.number).at;
        const char* why = !parts_.vending.feature.on() ? "that part of the mod has given up" : !core.shared() ? "this level is not shared yet" : "the others have no such machine";
        if (common) COOP_INFO("world: vending machine at %.1f %.1f %.1f goes by what all have said from now on", double(at.x), double(at.y), double(at.z));
        else COOP_INFO("world: vending machine at %.1f %.1f %.1f goes by this game alone, %s: lid %s, tray %s", double(at.x), double(at.y), double(at.z), why, lid ? "open" : "shut", tray ? "out" : "in");
    }
}

bool VendingMachines::turns(int number, bool lid, bool tray) {
    for (Machine& m : machines_)
        if (m.number == number && (m.lid != lid || m.tray != tray)) {
            m.lid = lid, m.tray = tray;
            return true;
        }
    return false;
}

bool VendingMachines::seen_from(int number, Vec3 point, Vec3& out) {
    Machine* m = get(number);
    if (!m) return false;
    g::Transform* t = m->it->get_transform();
    out = conjugate(il2::fast::rotation(t)) * (point - il2::fast::position(t));
    return true;
}

// ---- uploads

/// Not from a screen: those know it only when my player has stood there. Null: no profile.
g::VendOS_VendOsSaveData* VendingMachines::save() {
    if (COOP_MUT("uploads_wait_for_the_screen")) return machines_.empty() ? nullptr : machines_.front().screen->SaveData_backing().get();
    auto* profile = il2::try_cast<g::SaveDataScope>(reinterpret_cast<il2::Object*>(g::SaveManager::get_CurrentProfile()));
    return profile ? profile->GetOrCreateComponent<g::VendOS_VendOsSaveData*>("footlong.base", "VendOS") : nullptr;
}

bool VendingMachines::not_uploaded(std::span<const u16> items, std::vector<u16>& out) {
    bool known = false;
    run(parts_.uploads, "what my player has uploaded", [&] {
        g::VendOS_VendOsSaveData* mine = save();
        if (!mine) return;
        for (const u16 item : items) {
            // What this game does not have nobody can miss.
            g::ItemDef* definition = content::item(item);
            if (definition && !mine->UploadedItems_backing()->Contains(definition->RefId())) out.push_back(item);
        }
        known = true;
    });
    return known;
}

VendingMachines::Machine* VendingMachines::before_chipr() {
    for (Machine& m : machines_) {
        g::ChipR* page = m.it.live() ? m.chips.live() : nullptr;
        if (!page || !on(m) || m.screen->_currentlyOpenedApp().get() != page || !m.screen->InHubMode_backing()) continue;
        if (page->_uploadButton()->m_Interactable() && page->ItemsToUpload()) return &m;
    }
    return nullptr;
}

bool VendingMachines::offered(std::vector<u16>& out) {
    run(parts_.uploads, "what the button would upload", [&] {
        Machine* m = before_chipr();
        if (!m) return;
        for (g::ItemDef* item : *m->chips->ItemsToUpload()) out.push_back(content::index_of(item));
    });
    return !out.empty();
}

bool VendingMachines::press_upload() {
    return run(parts_.uploads, "upload what somebody else has uploaded", [&] {
        if (Machine* m = before_chipr()) m->chips->StartUpload();
    });
}

bool VendingMachines::write_down(std::span<const u16> items) {
    return run(parts_.uploads, "write down what somebody else has uploaded", [&] {
        g::VendOS_VendOsSaveData* mine = save();
        if (!mine) il2::fail("there is no save");
        for (const u16 item : items)
            if (g::ItemDef* definition = content::item(item)) mine->UploadedItems_backing()->Add(definition->RefId());
        mine->SetDirtyAndSave();
        // Elsewhere no page asks for it.
        for (Machine& m : machines_) m.old |= m.screen.live() && m.screen->InHubMode_backing();
    });
}

void VendingMachines::tell_upload(int how_many, rep::PeerId by) {
    const net::Peer* he = by == rep::kNoPeer ? nullptr : mod::session::player(by);
    const std::string who = he ? letters::alone(he->called()) : std::string();
    const std::string text = std::to_string(how_many) + (how_many == 1 ? " new thing" : " new things") + " for your Vend-O. " +
                             (who.empty() ? (how_many == 1 ? "It was" : "They were") + std::string(" uploaded in this game.") : who + " has uploaded " + (how_many == 1 ? "it." : "them."));
    mod::app::toast("Uploaded", text.c_str());
}

void VendingMachines::items_of(g::ChipR* page, std::vector<u16>& on_chips, std::vector<u16>& new_for_me) {
    const auto collect = [](il2::HashSet<g::ItemDef*>* from, std::vector<u16>& to) {
        if (!from) return;
        for (g::ItemDef* item : *from)
            if (const content::Index i = content::index_of(item); i != content::kNone) to.push_back(i);
    };
    collect(page->_currentChipItems(), on_chips);
    collect(page->ItemsToUpload(), new_for_me);
}

}  // namespace coop::world::glue
