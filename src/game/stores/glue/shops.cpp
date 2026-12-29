// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong.Content.Definitions/FacilityFlagDef.hpp"
#include "gen/Footlong.Content.Definitions/ItemDef.hpp"
#include "gen/Footlong.Content.Definitions/StoreDef.hpp"
#include "gen/Footlong.Content.Definitions/StoreDef_Inventory.hpp"
#include "gen/Footlong.Content.System/ExternalReference.hpp"
#include "gen/Footlong.Content.System/InternalReference_1.hpp"
#include "gen/Footlong/DeterministicRandom.hpp"
#include "gen/Footlong/FlagManager.hpp"
#include "gen/Footlong/Singleton_1.hpp"
#include "gen/Footlong/Sosig.hpp"
#include "gen/Footlong/SosigBody.hpp"
#include "gen/Footlong/SosigLink.hpp"
#include "gen/Footlong/SosigNPCSpawner.hpp"
#include "gen/Footlong/Store.hpp"
#include "gen/Footlong/StoreBox.hpp"
#include "gen/Footlong/StoreCheckOut.hpp"
#include "gen/Footlong/StoreManager.hpp"
#include "gen/Footlong/StoreManager_StoreSaveData.hpp"
#include "gen/Footlong/StoreShelf.hpp"
#include "gen/Footlong/StoreShelf_BoxPlacement.hpp"
#include "gen/Footlong/Store_SavedState.hpp"
#include "gen/Footlong/Store_SavedState_SavedBox.hpp"
#include "gen/Footlong/Volume.hpp"
#include "gen/UnityEngine.CoreModule/Awaitable.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "il2/fast.hpp"
#include "il2/il2.hpp"

#include "game/stores/glue/shops.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>

#include "base/log.hpp"
#include "game/enemies/enemies.hpp"
#include "game/items/items.hpp"
#include "game/stores/stores.hpp"

namespace coop::stores {

namespace g = ::game;
using il2::alive;

namespace {

g::StoreDef* definition(g::Store* store) {
    g::StoreDef* def = nullptr;
    return store->storeDef().TryGetAsset(def) && alive(def) ? def : nullptr;
}

g::StoreManager* manager() {
    g::StoreManager* m = g::Singleton_1<g::StoreManager*>::_instance();
    if (!alive(m)) il2::fail("the game has nobody who knows of its stores");
    return m;
}

g::Store_SavedState* saved(g::Store* store) {
    g::Store_SavedState* state = nullptr;
    return manager()->LoadSavedStore(store->storeDef(), state) ? state : nullptr;
}

bool sells(g::StoreBox* box) { return alive(box) && box->purchasable() && !box->purchased(); }

}  // namespace

// ---- which stores there are

/// In the order of their names, so that every machine calls them by the same number: also those that the game has switched off.
void Shops::look() {
    looked_ = true;
    stores_.clear();
    scanners_.clear();
    guard(singles_, "look for the stores", [&] {
        std::vector<std::pair<std::string, g::Store*>> all;
        for (g::Store* one : *il2::find_objects<g::Store>(true)) all.emplace_back(il2::to_utf8(one->storeDef()._refId.get()), one);
        std::sort(all.begin(), all.end());
        if (all.size() > size_t(kMost)) COOP_WARN("stores: there are %d of them, and only %d can be common", int(all.size()), kMost), all.resize(size_t(kMost));
        for (const auto& [name, one] : all) stores_.emplace_back(one);
        if (stores_.empty()) return;
        for (g::StoreCheckOut* one : *il2::find_objects<g::StoreCheckOut>(true)) scanners_.emplace_back(one);
    });
}

int Shops::number(g::Store* store) {
    const auto at = [&] {
        for (size_t i = 0; i < stores_.size(); i++)
            if (stores_[i].get() == store && stores_[i].live()) return int(i) + 1;
        return 0;
    };
    if (const int n = at(); n || !alive(store)) return n;
    look();
    return at();
}

g::Store* Shops::store(int n) {
    if (count() < n || n < 1) return nullptr;
    return stores_[size_t(n - 1)].live();
}

int Shops::count() {
    if (!looked_) look();
    if (!stores_.empty() && !stores_.front().live()) stores_.clear(), scanners_.clear();
    return int(stores_.size());
}

void Shops::forget() {
    looked_ = false;
    stores_.clear();
    scanners_.clear();
    boxes_.clear();
    picture_.reset();
    picture_of_ = -1;
}

bool Shops::inside(int n, Vec3 p) {
    return ask("ask whether something is in a store", false, [&] {
        g::Store* s = store(n);
        return s && alive(s->volume().get()) && s->volume()->ContainsPoint(p);
    });
}

std::string Shops::merchant_near(int n, Vec3 at, float within) {
    return ask("ask whose merchant stands there", std::string(), [&]() -> std::string {
        g::Store* s = store(n);
        g::Sosig* he = s && alive(s->merchant().get()) ? s->merchant()->Sosig_backing().get() : nullptr;
        g::SosigBody* body = alive(he) ? he->body().get() : nullptr;
        g::SosigLink* middle = alive(body) ? body->get_CoreLink() : nullptr;
        if (!alive(middle) || distance(il2::fast::position(middle->get_transform()), at) >= within) return {};
        g::StoreDef* def = definition(s);
        return def ? il2::to_utf8(def->facilityFlag()._refId) : std::string();
    });
}

/// As StoreBox.PriceWithDiscount: a part of a coin is a whole one.
int Shops::price(int n, int without_discount) {
    return ask("ask for a discount", without_discount, [&] {
        g::Store* s = store(n);
        return s ? int(std::ceil(s->GetDiscountMultiplier() * float(without_discount))) : without_discount;
    });
}

bool Shops::stands_open(int n) {
    g::Store* s = store(n);
    return s && il2::fast::active_self(s->get_gameObject());
}

/// Its own Start() calls the merchant.
bool Shops::untouched(int n) {
    return ask("ask whether a store has been opened", false, [&] {
        g::Store* s = store(n);
        return s && alive(s->merchant().get()) && !s->merchant()->Sosig_backing();
    });
}

bool Shops::found(int n) {
    return ask("ask for a merchant", false, [&] {
        g::Store* s = store(n);
        g::StoreDef* def = s ? definition(s) : nullptr;
        if (!def) return false;
        g::FacilityFlagDef* flag = nullptr;
        return !def->facilityFlag().TryGetAsset(flag) || !alive(flag) || g::FlagManager::GetFlagValue(flag) >= 2;
    });
}

void Shops::start(int n) {
    starts_ = true;
    guard(singles_, "open a store", [&] {
        if (g::Store* s = store(n)) s->Start();
    });
    starts_ = false;
}

// ---- its merchant

void Shops::call_merchant(int n) {
    guard(singles_, "call a merchant", [&] {
        if (g::Store* s = store(n); s && alive(s->merchant().get())) s->merchant()->Spawn();
    });
}

/// One who has vanished without having died is not dead, as in the game.
Port::Death Shops::death(int n) {
    return ask("look at a merchant", Death::None, [&] {
        g::Store* s = store(n);
        g::Sosig* who = s && alive(s->merchant().get()) ? s->merchant()->Sosig_backing().get() : nullptr;
        return !alive(who) || !who->get_Dead() ? Death::None : enemies::common_person(who) ? Death::Common : Death::Own;
    });
}

void Shops::mourn(int n) {
    guard(singles_, "a merchant has died", [&] {
        if (g::Store* s = store(n)) s->MerchantDied();
    });
}

bool Shops::sells_to_nobody(int n) {
    return ask("ask whether a store sells", true, [&] {
        g::Store* s = store(n);
        return !s || s->DisallowCheckout();
    });
}

// ---- its goods

void Shops::each_scanner(int n, const std::function<void(g::StoreCheckOut*)>& f) {
    g::Store* s = store(n);
    for (const auto& one : scanners_)
        if (g::StoreCheckOut* scanner = one.live(); scanner && s && scanner->store().get() == s) f(scanner);
}

void Shops::stop_scanners(int n) {
    guard(singles_, "stop the scanners of a store", [&] {
        each_scanner(n, [](g::StoreCheckOut* scanner) {
            scanner->StopAllCoroutines();
            scanner->OnEnable();  // no scan is under way, and its light is off
            if (scanner->nearbyBoxes()) scanner->nearbyBoxes()->Clear();
        });
    });
}

void Shops::forget_goods(int n) {
    guard(singles_, "clear the list of a store", [&] {
        g::Store* s = store(n);
        if (!s) return;
        if (s->boxesForSale()) s->boxesForSale()->Clear();
        auto* sections = s->sections().get();
        for (int i = 0; sections && i < sections->size(); i++) {
            auto* shelves = (*sections)[i].shelves.get();
            for (int k = 0; shelves && k < shelves->size(); k++)
                if (g::StoreShelf* shelf = (*shelves)[k]; alive(shelf) && shelf->boxes()) shelf->boxes()->Clear();
        }
    });
}

bool Shops::has_saved_goods(int n) {
    return ask("look into the save of the stores", true, [&] {
        g::Store* s = store(n);
        return s && saved(s) != nullptr;
    });
}

void Shops::save_has_changed() {
    guard(singles_, "say that the save of the stores has changed", [&] {
        if (g::StoreManager_StoreSaveData* data = manager()->get_SaveData()) data->SetDirty();
    });
}

/// What Store.RestoreState() and RestockStoreAsync() do in one go: a box of those that are written down, or the goods of one inventory.
Port::Filled Shops::fill(int n, int step, bool at_once) {
    return ask("put goods on the shelves", Filled::Failed, [&] {
        g::Store* s = store(n);
        if (!s) il2::fail("the store is gone");
        if (g::Store_SavedState* state = saved(s)) {
            auto* boxes = state->boxes().get();
            const int all = boxes ? boxes->size() : 0;
            if (step >= all) return Filled::Done;
            g::Store_SavedState_SavedBox* box = (*boxes)[step];
            const std::string what = il2::to_utf8(box->item()._refId.get());
            // Also one that only this game has: it has no number.
            g::ItemDef* item = COOP_MUT("goods_out_of_a_pack_are_lost") ? content::item(content::index_of(what)) : content::asset<g::ItemDef>(what);
            if (item) {
                // Else the game stands still until its picture is there.
                if (std::exchange(picture_of_, n * 1000 + step) != n * 1000 + step) picture_ = ghost::glue::small_assets().get(item->_icon().get());
                if (picture_.busy() && !at_once) return Filled::Working;
                const i32 chance = g::DeterministicRandom::NonDeterministic()->get_Int();
                s->TrySpawnItemFixedPrice(item, box->price(), box->sectionID().get(), s->GetShelvesWithID(box->sectionID().get()), chance);
            }
            if (step + 1 < all) return Filled::More;
            picture_.reset();
            picture_of_ = -1;
            return Filled::Done;
        }
        g::StoreDef* def = definition(s);
        auto* inventories = def ? def->inventories().get() : nullptr;
        const int all = inventories ? inventories->size() : 0;
        if (step >= all) return Filled::Done;
        if (!s->random()) s->random() = g::DeterministicRandom::NonDeterministic();
        s->RestockInventory((*inventories)[step], s->random()->get_Int());
        return step + 1 < all ? Filled::More : Filled::Done;
    });
}

void Shops::list(int n, std::span<const u32> things) {
    guard(singles_, "make the list of a store", [&] {
        g::Store* s = store(n);
        auto* all = s ? s->boxesForSale().get() : nullptr;
        if (!all) return;
        all->Clear();
        for (const u32 t : things)
            if (g::StoreBox* box = t && t <= boxes_.size() ? boxes_[t - 1].live() : nullptr; sells(box)) all->Add(box);
    });
}

void Shops::list_what_is_there(int n) {
    guard(singles_, "make the list of a store from what stands there", [&] {
        g::Store* s = store(n);
        auto* all = s ? s->boxesForSale().get() : nullptr;
        if (!all) return;
        all->Clear();
        for (g::StoreBox* box : *il2::find_objects<g::StoreBox>(true))
            if (sells(box) && box->store().get() == s) all->Add(box);
    });
}

void Shops::save(int n) {
    guard(singles_, "write down what a store has", [&] {
        if (g::Store* s = store(n)) manager()->SaveStore(s);
    });
}

// ---- the items

u64 Shops::goods_version() { return items::for_sale_version(); }

void Shops::goods(std::vector<Good>& out) {
    boxes_.clear();
    items::each_for_sale([&](int n, g::GameObject* object, rep::EntityId id) {
        g::StoreBox* box = object ? il2::get_component<g::StoreBox>(object) : nullptr;
        if (box) boxes_.emplace_back(box);
        out.push_back({n, box ? u32(boxes_.size()) : 0, id});
    });
}

}  // namespace coop::stores
