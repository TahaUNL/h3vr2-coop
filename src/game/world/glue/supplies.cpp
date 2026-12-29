#include "gen/Footlong.Content.Definitions/BaseUpgradeDef_Level.hpp"
#include "gen/Footlong.Content.Definitions/Currencies.hpp"
#include "gen/Footlong.Content.Definitions/GameModeDef.hpp"
#include "gen/Footlong.Content.Definitions/ItemDef.hpp"
#include "gen/Footlong.Content.Definitions/SceneDef.hpp"
#include "gen/Footlong/ItemSpawner.hpp"
#include "gen/Footlong/PlayerResources.hpp"
#include "gen/Footlong/SpawnModal.hpp"
#include "gen/Footlong/TippyTerminal.hpp"
#include "gen/Footlong/UpgradableItem.hpp"
#include "gen/Footlong/UpgradeModal.hpp"
#include "gen/Footlong/UpgradePanel.hpp"
#include "gen/Footlong/VendOS.hpp"
#include "gen/UnityEngine.CoreModule/Coroutine.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"

#include "game/world/glue/supplies.hpp"

#include "base/mutation.hpp"

namespace coop::world::glue {

namespace g = ::game;

namespace {

Units units(const g::Currencies& c) { return {c.Meat, c.Metal, c.Mustard}; }

/// One that fails is left alone from then on.
template <class W, class F>
void each_open(Part& screens, const char* what, std::vector<il2::Handle<W>>& windows, F&& f) {
    for (auto& one : windows) {
        const bool fine = run(screens, what, [&] {
            W* window = one.live();
            if (window && il2::fast::active_self(window->get_gameObject())) f(window);
        });
        if (!fine && !COOP_MUT("bad_screens_are_tried_again")) one.reset();
    }
}

}  // namespace

void Supplies::clear() {
    looked_ = false;
    machines_.clear();
    purchases_.clear();
    upgrades_.clear();
}

void Supplies::find_machines() {
    for (g::VendOS* one : *il2::find_objects<g::VendOS>(true)) machines_.emplace_back(one);
    if (machines_.empty()) return;
    most_ = units(machines_.front()->_internalCurrencyCapacities());
    // The game empties the stock of the last level when somebody looks at it in this one. That is now.
    if (!COOP_MUT("the_last_stock_comes_along")) machines_.front()->ValidateState();
}

void Supplies::find_windows() {
    for (g::SpawnModal* one : *il2::find_objects<g::SpawnModal>(true)) purchases_.emplace_back(one);
    for (g::UpgradeModal* one : *il2::find_objects<g::UpgradeModal>(true)) upgrades_.emplace_back(one);
}

g::VendOS* Supplies::a_machine() const {
    for (const auto& one : machines_)
        if (g::VendOS* v = one.live()) return v;
    return nullptr;
}

/// Runs in every frame.
bool Supplies::read(int machine, StockPort::Stock& out) {
    if (machine != StockPort::kVending) {
        Thing* t = things_.get(machine);
        auto* terminal = t && t->cls == Class::AmmoTerminal ? static_cast<g::TippyTerminal*>(t->it.get()) : nullptr;
        return run(parts_.stock, "read the metal of a terminal", [&] {
            if (!il2::alive(terminal)) terminal = nullptr;
            else out = {.units = {.metal = terminal->metalRemaining()}, .most = {.metal = terminal->_metalCapacity()}};
        }) && terminal;
    }
    if (!looked_) {
        looked_ = true;
        if (!run(parts_.stock, "look for vending machines", [&] { find_machines(); })) machines_.clear();
        run(parts_.screens, "look for their windows", [&] { find_windows(); });
    }
    if (machines_.empty()) return false;
    return run(parts_.stock, "read the stock", [&] {
        // Whoever puts something in or takes something out writes to this field, some with a copy of the function that does it.
        const std::array<const void*, 3> now{g::VendOS::_lastSceneDef().get(), g::VendOS::_lastGameModeDef().get(), g::VendOS::_lastLevel().get()};
        if (now != belongs_to_) {
            belongs_to_ = now;
            begun_++;
        }
        out = {units(g::VendOS::_sharedInternalCurrency()), most_, begun_};
    });
}

void Supplies::set(int machine, const Units& u) {
    if (machine == StockPort::kVending) return set_vending(u);
    Thing* t = things_.get(machine);
    auto* terminal = t ? static_cast<g::TippyTerminal*>(t->it.get()) : nullptr;
    if (!il2::alive(terminal)) return;
    run(parts_.stock, "the metal of a terminal", [&] {
        terminal->metalRemaining() = u.metal;
        terminal->metalAnimating() = true;  // it sinks to where it belongs, whoever stands there
    });
    // Its number goes on without its screen.
    if (!t->broken) t->broken = !run(parts_.screens, "the screen of a terminal", [&] { terminal->UpdateUi(); }) && !COOP_MUT("bad_screens_are_tried_again");
}

void Supplies::set_vending(const Units& u) {
    const bool done = run(parts_.stock, "the stock of the vending machines", [&] {
        g::VendOS* machine = a_machine();
        if (!machine) return;
        machine->ValidateState();  // or the next one who looks would empty it again
        g::Currencies& all = g::VendOS::_sharedInternalCurrency();
        all.Meat = u.meat;
        all.Metal = u.metal;
        all.Mustard = u.mustard;
    });
    if (!done || COOP_MUT("windows_stay_as_they_are")) return;
    // Every page looks at the stock by itself, all the time, and two windows do not. This one does when it opens, and what it says then is
    // all that decides whether its button works.
    each_open(parts_.screens, "the window of a purchase", purchases_, [](g::SpawnModal* window) {
        if (il2::alive(window->_itemDef().get())) window->_playerResources()->SetItem(window->_itemDef(), window->_itemSpawner());
    });
    // This one never does. Pressed when it is not enough it does nothing and says nothing, so it goes: the page behind it says why.
    each_open(parts_.screens, "the window of an upgrade", upgrades_, [](g::UpgradeModal* window) {
        g::UpgradableItem* wanted = window->_upgradable();
        // Who has just pressed has paid, and it closes by itself as soon as he has it.
        if (!il2::alive(wanted) || window->_upgradeCoroutine().get() || COOP_MUT("upgrades_too_dear_stay_open")) return;
        // Hide() comes to the same, but it fades, and nothing does while the player stands so far away that the screen is off.
        if (g::Currencies::op_LessThan(g::VendOS::_sharedInternalCurrency(), wanted->_upgradePanel()->_levelDef()->_cost())) window->Reset();
    });
}

}  // namespace coop::world::glue
