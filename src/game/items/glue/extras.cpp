#include "gen/Footlong.Content.Definitions/StoreDef.hpp"
#include "gen/Footlong.Content.Definitions/StoreDef_Inventory.hpp"
#include "gen/Footlong/Attachment.hpp"
#include "gen/Footlong/AttachmentMount.hpp"
#include "gen/Footlong/Attachment_MountedState.hpp"
#include "gen/Footlong/BackpackCarryWeightDisplay.hpp"
#include "gen/Footlong/BackpackWorldLockedDisplay.hpp"
#include "gen/Footlong/Bag.hpp"
#include "gen/Footlong/AxisUtils.hpp"
#include "gen/Footlong/Barrel.hpp"
#include "gen/Footlong/BoltAction.hpp"
#include "gen/Footlong/BoltActionFirearm.hpp"
#include "gen/Footlong/BoltAction_BoltActionBreech.hpp"
#include "gen/Footlong/BoltCatch.hpp"
#include "gen/Footlong/BreachLoadingFirearm.hpp"
#include "gen/Footlong/BreachLoadingFirearm_BreachLoadingTypes.hpp"
#include "gen/Footlong/BreakActionHingePhysical.hpp"
#include "gen/Footlong/BreakActionHingePhysical_EjectorType.hpp"
#include "gen/Footlong/CHIP.hpp"
#include "gen/Footlong/Chamber.hpp"
#include "gen/Footlong/CyclicBolt.hpp"
#include "gen/Footlong/CyclicBoltCollection.hpp"
#include "gen/Footlong/CyclicBoltHandle.hpp"
#include "gen/Footlong/CyclicBoltHandle_BoltHandleLocking.hpp"
#include "gen/Footlong/CyclicBoltHandle_HandleType.hpp"
#include "gen/Footlong/CyclicBoltHoldOpen.hpp"
#include "gen/Footlong/CyclicBolt_Breech.hpp"
#include "gen/Footlong/CyclicBolt_BreechCollection.hpp"
#include "gen/Footlong/DerringerLinearBarrel.hpp"
#include "gen/Footlong/DustCover.hpp"
#include "gen/Footlong/FallingBlock.hpp"
#include "gen/Footlong/FireControlGroup.hpp"
#include "gen/Footlong/FireControlGroup_FCGHammer.hpp"
#include "gen/Footlong/FireControlGroup_FCGSelector.hpp"
#include "gen/Footlong/FireControlGroup_FCGSelectorSet.hpp"
#include "gen/Footlong/FirearmBase.hpp"
#include "gen/Footlong/Flagtachment.hpp"
#include "gen/Footlong/FoldingSight.hpp"
#include "gen/Footlong/FoldingStock.hpp"
#include "gen/Footlong/AdjustableStock.hpp"
#include "gen/Footlong/DoNotAutoStore.hpp"
#include "gen/Footlong/GrabPoint.hpp"
#include "gen/Footlong/GridStorage.hpp"
#include "gen/Footlong/GridStorage_GridStored.hpp"
#include "gen/Footlong/Hammer.hpp"
#include "gen/Footlong/HammerCollection.hpp"
#include "gen/Footlong/HandGrenade.hpp"
#include "gen/Footlong/HandGrenade_Pin.hpp"
#include "gen/Footlong/HandGrenade_ThreadedCap.hpp"
#include "gen/Footlong/IStorage_ObjectStorage.hpp"
#include "gen/Footlong/Interactable.hpp"
#include "gen/Footlong/LaserAttachment.hpp"
#include "gen/Footlong/Magazine.hpp"
#include "gen/Footlong/MagazineCarrierLifter.hpp"
#include "gen/Footlong/MagazineCarrierLifter_RoundCarrier.hpp"
#include "gen/Footlong/MagazineWell.hpp"
#include "gen/Footlong/MagazineWell_InsertionType.hpp"
#include "gen/Footlong/MenuToggleableVisuals.hpp"
#include "gen/Footlong/Pocket.hpp"
#include "gen/Footlong/QDMuzzleInteraction.hpp"
#include "gen/Footlong/QDMuzzleInteraction_ThreadedComponent.hpp"
#include "gen/Footlong/ReflexSight.hpp"
#include "gen/Footlong/Revolver.hpp"
#include "gen/Footlong/RevolverSpeedloader.hpp"
#include "gen/Footlong/RevolverSpeedloader_RoundSlot.hpp"
#include "gen/Footlong/Revolver_RevolverCylinder.hpp"
#include "gen/Footlong/Round.hpp"
#include "gen/Footlong/RoundData.hpp"
#include "gen/Footlong/RoundHolder.hpp"
#include "gen/Footlong/RollingBlock.hpp"
#include "gen/Footlong/Scope.hpp"
#include "gen/Footlong/ScopeMagnificationWheel.hpp"
#include "gen/Footlong/ScopeRotatingPrismLever.hpp"
#include "gen/Footlong/SelectorSwitch.hpp"
#include "gen/Footlong/SelfLoadingFirearm.hpp"
#include "gen/Footlong/SimpleGun.hpp"
#include "gen/Footlong/SosigGun.hpp"
#include "gen/Footlong/Stickable.hpp"
#include "gen/Footlong/Storable.hpp"
#include "gen/Footlong/Store.hpp"
#include "gen/Footlong/StoreBox.hpp"
#include "gen/Footlong/StripperClip.hpp"
#include "gen/Footlong/StripperClipSocket.hpp"
#include "gen/Footlong/TangentSight.hpp"
#include "gen/Footlong/TechGrenade.hpp"
#include "gen/Footlong/TeleportHomeIfLeaveVolume.hpp"
#include "gen/Footlong/Trapdoor.hpp"
#include "gen/Footlong/VerletIntegrator.hpp"
#include "gen/Footlong/VirtualJoint.hpp"
#include "gen/Footlong/VirtualRigidbody.hpp"
#include "gen/Footlong/Wearable.hpp"
#include "gen/UnityEngine.PhysicsModule/Collider.hpp"
#include "gen/UnityEngine.PhysicsModule/Rigidbody.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/MonoBehaviour.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "il2/il2.hpp"

#include "game/items/glue/extras.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <utility>

#include "base/hash.hpp"
#include "base/mutation.hpp"
#include "game/content.hpp"
#include "game/items/port.hpp"
#include "game/stores/stores.hpp"
#include "mod/module.hpp"

namespace coop::items {

namespace g = ::game;
using il2::alive;

// ---- readings

namespace {
constexpr float kSame = 1.0f / 200;
constexpr float kElsewhere = 1.0f / 20, kStill = kElsewhere / 2;  // of the way of something that hangs
constexpr double kRests = 0.5;                                    // seconds
constexpr double kUnseen = 0.1;                                   // seconds without a look, in which it can have been anywhere
}

void Reading::exact(u64 v) { firm_ = mix64((firm_ ^ v) + 0x9E3779B97F4A7C15ull); }

void Reading::contents(g::ItemDef* definition) {
    exact(static_cast<const void*>(definition));
    if (definition && content::more_than_the_game()) only_here_ |= content::only_here(definition);
}

void Reading::round(g::RoundData* r) {
    g::ItemDef* definition = r ? r->def().get() : nullptr;
    exact(static_cast<const void*>(definition));
    // Told as the round of the game that is most like it. A calibre that the game does not have nobody can be told.
    if (definition && content::more_than_the_game()) only_here_ |= content::only_here(definition) && content::stand_in(definition) == content::kNone;
    exact(r && r->fired());
}

void Reading::rounds(g::RoundHolder* holder) {
    auto* all = holder ? holder->_rounds().get() : nullptr;
    exact(u64(all ? all->size() : 0));
    for (int i = 0; all && i < all->size(); i++) round((*all)[i]);
}

bool Reading::replaces(Reading& kept, const char** where) const {
    if (distance(kept) < (COOP_MUT("trembles") ? 1e-6 : 1)) {
        if (named_ && !kept.named_ && !COOP_MUT("nobody_knows_what_it_was")) kept.parts_ = parts_, kept.named_ = true;
        return false;
    }
    if (where) *where = first_difference(kept);
    kept = *this;
    return true;
}

const char* Reading::first_difference(const Reading& other) const {
    for (size_t i = 0; i < parts_.size() && i < other.parts_.size(); i++) {
        const auto end = [i](const Reading& r) { return i + 1 < r.parts_.size() ? r.parts_[i + 1] : Part{nullptr, r.trembles_.size(), r.firm_}; };
        const Part here = parts_[i], there = other.parts_[i], end_here = end(*this), end_there = end(other);
        if (end_here.firm != end_there.firm || end_here.first - here.first != end_there.first - there.first) return here.name;
        for (size_t k = here.first; k < end_here.first; k++)
            if (std::fabs(trembles_[k] - other.trembles_[k]) >= kSame) return here.name;
    }
    return nullptr;
}

double Reading::distance(const Reading& other) const {
    if (firm_ != other.firm_ || trembles_.size() != other.trembles_.size()) return 1e9;
    double most = 0;
    for (size_t i = 0; i < trembles_.size(); i++) {
        // Two that are no numbers are the same.
        if (trembles_[i] == other.trembles_[i] || (std::isnan(trembles_[i]) && std::isnan(other.trembles_[i]))) continue;
        const double d = std::fabs(double(trembles_[i]) - double(other.trembles_[i])) / kSame;
        most = std::max(most, std::isnan(d) ? 1e9 : d);
    }
    return most;
}

bool Hanging::news(const std::vector<float>& at, double now) {
    bool moves = now - std::exchange(asked_, now) > kUnseen && !COOP_MUT("two_looks_are_enough");
    elsewhere_ = false;
    if (at.size() != told_.size()) {
        told_ = here_ = at;
        since_ = now;
        return false;
    }
    for (size_t i = 0; i < at.size(); i++) {
        moves |= !(std::fabs(at[i] - here_[i]) < kStill);
        elsewhere_ |= !(std::fabs(at[i] - told_[i]) < kElsewhere);
    }
    if (moves && !COOP_MUT("told_while_it_swings")) {
        here_ = at;
        since_ = now;
    }
    if (!elsewhere_ || (now - since_ < kRests && !COOP_MUT("told_while_it_swings"))) return false;
    told_ = at;
    elsewhere_ = false;
    return true;
}

// ---- which scripts an item has

struct Works::Found {
    il2::Handle<g::GameObject> object;
    il2::Handle<il2::Array<g::MonoBehaviour*>> keep, keep_barrel;  // the scripts, and by them everything below

    std::vector<g::Chamber*> chambers;
    g::SelfLoadingFirearm* automatic = nullptr;
    std::vector<g::CyclicBolt*> bolts;
    std::vector<g::CyclicBolt_Breech*> breeches;
    g::BoltActionFirearm* by_hand = nullptr;
    g::BreachLoadingFirearm* breach = nullptr;
    g::Revolver* revolver = nullptr;
    std::vector<g::Hammer*> hammers;
    g::SelectorSwitch* selector = nullptr;

    std::vector<g::CyclicBoltHandle*> handles;
    std::vector<g::MagazineCarrierLifter*> lifters;
    std::vector<g::Magazine*> magazines;
    std::vector<g::MagazineWell*> wells;
    std::vector<g::StripperClipSocket*> sockets;
    std::vector<g::StripperClip*> clips;
    std::vector<g::RevolverSpeedloader*> loaders;
    std::vector<g::Round*> rounds;
    std::vector<g::AttachmentMount*> mounts;
    std::vector<g::QDMuzzleInteraction*> quick_detach;
    std::vector<g::FoldingStock*> folding_stocks;
    std::vector<g::AdjustableStock*> stocks;
    std::vector<g::DustCover*> covers;
    std::vector<g::FoldingSight*> folding_sights;
    std::vector<g::TangentSight*> tangent_sights;
    std::vector<g::Scope*> scopes;
    std::vector<g::ScopeMagnificationWheel*> wheels;
    std::vector<g::ScopeRotatingPrismLever*> levers;
    std::vector<g::ReflexSight*> sights;
    std::vector<g::LaserAttachment*> lasers;
    std::vector<g::MenuToggleableVisuals*> visuals;
    std::vector<g::Flagtachment*> flags;
    std::vector<g::Pocket*> pockets;
    std::vector<g::GridStorage*> grids;
    std::vector<g::Bag*> bags;
    std::vector<g::StoreBox*> boxes;
    std::vector<g::CHIP*> chips;
    std::vector<g::HandGrenade*> grenades;
    std::vector<g::TechGrenade*> tech;
    std::vector<g::SosigGun*> enemy_guns;
    std::vector<g::SimpleGun*> simple_guns;
    std::vector<g::Stickable*> darts;

    // Of a grenade, which cannot be asked for it: the first Start() rolls new times, and a tech grenade that is switched
    // off for a moment forgets that it was set off.
    bool burns = false;
    float goes_off = 0, armed = 0;  // host time
    bool to_finish = false;         // these have still to be told to it
    Pose home;                      // of a box that nobody has paid for: there it flies when it leaves the store. Its own Start() takes the place where it was built for that
    bool home_waits = false;        // … and has not run yet
    rep::PeerId thrown_by = rep::kNoPeer;  // so far: whoever has it in his hand when it begins to burn, or had it there last

    // Not mine: what the mod has borrowed.
    bool foreign = false;
    std::vector<bool> drops_free;   // of the wells
    std::vector<float> closes_at;   // of the bags
    std::vector<bool> hung_up;      // they hang in the air, and the game does not know that here
    std::vector<std::pair<bool, bool>> signs;  // and what they weigh and the lock are to be seen all the same
    // The first of the bags, while somebody else has it in his hand or is just letting go of it.
    struct {
        bool on = false, held = false, fixed = false;
        int goes = 0;   // 1: it unfolds, -1: it folds up
        float at = 1;   // 0: folded
    } his;

    Found(g::GameObject* root, g::GameObject* barrel);
    void look_at(il2::Array<g::MonoBehaviour*>*);
    void gun(g::FirearmBase*);
    void write(const Extra&);
    void watch(g::TechGrenade*, double now);
    void watch(g::HandGrenade*);
    bool ready() const;
    bool hangs(size_t bag) const { return bags[bag]->_worldLocked() || (bag < hung_up.size() && hung_up[bag]); }
    g::BreakActionHingePhysical* hinge() const;
    g::DerringerLinearBarrel* slide() const;
    Pose way_home(g::StoreBox*) const;
    void show_all_signs();
};

namespace {

/// The kind of a script by its class, asked for once per class.
enum class Kind : u8 {
    Other, Gun, Handle, Lifter, Magazine, Well, Socket, Clip, Loader, Round, Mount, QuickDetach, FoldingStock, Stock, Cover, FoldingSight, TangentSight,
    Scope, Wheel, Lever, Sight, Laser, Visuals, Flag, Pocket, Grid, Bag, Box, Chip, Grenade, Tech, EnemyGun, SimpleGun, Dart,
};

Kind kind_of(g::MonoBehaviour* script) {
    static std::unordered_map<const il2::Class*, Kind>& known = *new std::unordered_map<const il2::Class*, Kind>;
    const auto [at, fresh] = known.try_emplace(script->klass, Kind::Other);
    if (!fresh) return at->second;
    const auto is = [&]<class T>(Kind k) {
        if (il2::is<T>(script)) at->second = k;
    };
    is.template operator()<g::FirearmBase>(Kind::Gun);
    is.template operator()<g::CyclicBoltHandle>(Kind::Handle);
    is.template operator()<g::MagazineCarrierLifter>(Kind::Lifter);
    is.template operator()<g::Magazine>(Kind::Magazine);
    is.template operator()<g::MagazineWell>(Kind::Well);
    is.template operator()<g::StripperClipSocket>(Kind::Socket);
    is.template operator()<g::StripperClip>(Kind::Clip);
    is.template operator()<g::RevolverSpeedloader>(Kind::Loader);
    is.template operator()<g::Round>(Kind::Round);
    is.template operator()<g::AttachmentMount>(Kind::Mount);
    is.template operator()<g::QDMuzzleInteraction>(Kind::QuickDetach);
    is.template operator()<g::FoldingStock>(Kind::FoldingStock);
    is.template operator()<g::AdjustableStock>(Kind::Stock);
    is.template operator()<g::DustCover>(Kind::Cover);
    is.template operator()<g::FoldingSight>(Kind::FoldingSight);
    is.template operator()<g::TangentSight>(Kind::TangentSight);
    is.template operator()<g::Scope>(Kind::Scope);
    is.template operator()<g::ScopeMagnificationWheel>(Kind::Wheel);
    is.template operator()<g::ScopeRotatingPrismLever>(Kind::Lever);
    is.template operator()<g::ReflexSight>(Kind::Sight);
    is.template operator()<g::LaserAttachment>(Kind::Laser);
    is.template operator()<g::MenuToggleableVisuals>(Kind::Visuals);
    is.template operator()<g::Flagtachment>(Kind::Flag);
    is.template operator()<g::Pocket>(Kind::Pocket);
    is.template operator()<g::GridStorage>(Kind::Grid);
    is.template operator()<g::Bag>(Kind::Bag);
    is.template operator()<g::StoreBox>(Kind::Box);
    is.template operator()<g::CHIP>(Kind::Chip);
    is.template operator()<g::HandGrenade>(Kind::Grenade);
    is.template operator()<g::TechGrenade>(Kind::Tech);
    is.template operator()<g::SosigGun>(Kind::EnemyGun);
    is.template operator()<g::SimpleGun>(Kind::SimpleGun);
    is.template operator()<g::Stickable>(Kind::Dart);
    return at->second;
}

template <class T, class F>
void each(il2::Array<T>* all, F&& f) {
    for (int i = 0; all && i < all->size(); i++)
        if (auto* one = (*all)[i].get()) f(one);
}

}  // namespace

Works::Found::Found(g::GameObject* root, g::GameObject* barrel) : object(root) {
    keep = il2::get_components<g::MonoBehaviour>(root, il2::kChildren | il2::kInactiveToo);
    look_at(keep);
    // As long as it is joined to the gun or stands open it is not below it.
    for (g::Transform* t = barrel ? barrel->get_transform() : nullptr; t; t = il2::fast::parent(t))
        if (t == root->get_transform()) barrel = nullptr;
    if (!barrel) return;
    keep_barrel = il2::get_components<g::MonoBehaviour>(barrel, il2::kChildren | il2::kInactiveToo);
    look_at(keep_barrel);
}

void Works::Found::look_at(il2::Array<g::MonoBehaviour*>* all) {
    for (g::MonoBehaviour* s : *all) {
        if (!s) continue;
        const auto put = [s](auto& list) { list.push_back(reinterpret_cast<std::remove_reference_t<decltype(list[0])>>(s)); };
        switch (kind_of(s)) {
            case Kind::Other: break;
            case Kind::Gun: gun(reinterpret_cast<g::FirearmBase*>(s)); break;
            case Kind::Handle: put(handles); break;
            case Kind::Lifter: put(lifters); break;
            case Kind::Magazine: put(magazines); break;
            case Kind::Well: put(wells); break;
            case Kind::Socket: put(sockets); break;
            case Kind::Clip: put(clips); break;
            case Kind::Loader: put(loaders); break;
            case Kind::Round: put(rounds); break;
            case Kind::Mount: put(mounts); break;
            case Kind::QuickDetach: put(quick_detach); break;
            case Kind::FoldingStock: put(folding_stocks); break;
            case Kind::Stock: put(stocks); break;
            case Kind::Cover: put(covers); break;
            case Kind::FoldingSight: put(folding_sights); break;
            case Kind::TangentSight: put(tangent_sights); break;
            case Kind::Scope: put(scopes); break;
            case Kind::Wheel: put(wheels); break;
            case Kind::Lever: put(levers); break;
            case Kind::Sight: put(sights); break;
            case Kind::Laser: put(lasers); break;
            case Kind::Visuals: put(visuals); break;
            case Kind::Flag: put(flags); break;
            case Kind::Pocket: put(pockets); break;
            case Kind::Grid: put(grids); break;
            case Kind::Bag: put(bags); break;
            case Kind::Box: put(boxes); break;
            case Kind::Chip: put(chips); break;
            case Kind::Grenade: put(grenades); break;
            case Kind::Tech: put(tech); break;
            case Kind::EnemyGun: put(enemy_guns); break;
            case Kind::SimpleGun: put(simple_guns); break;
            case Kind::Dart: put(darts); break;
        }
    }
}

void Works::Found::gun(g::FirearmBase* any) {
    if ((revolver = il2::try_cast<g::Revolver>(any))) {
        if (revolver->cylinder()) each(revolver->cylinder()->chambers().get(), [&](g::Chamber* c) { chambers.push_back(c); });
        return;
    }
    each(any->GetBarrels(), [&](g::Barrel* b) {
        if (b->chamber()) chambers.push_back(b->chamber());
    });
    g::HammerCollection* of = nullptr;
    if ((automatic = il2::try_cast<g::SelfLoadingFirearm>(any)) && automatic->bolts()) {
        for (int i = 0; i < automatic->bolts()->get_Count(); i++) {
            g::CyclicBolt* bolt = automatic->bolts()->get_Item(i);
            if (!bolt || !bolt->breeches()) continue;
            bolts.push_back(bolt);
            for (int k = 0; k < bolt->breeches()->get_Count(); k++) breeches.push_back(bolt->breeches()->get_Item(k));
        }
    } else if ((by_hand = il2::try_cast<g::BoltActionFirearm>(any))) {
        of = by_hand->hammers();
        selector = by_hand->selectorSwitch();
    } else if ((breach = il2::try_cast<g::BreachLoadingFirearm>(any))) {
        of = breach->hammers();
        selector = breach->selectorSwitch();
    }
    if (of && of->_hasMultipleHammers()) each(of->_multiHammers().get(), [&](g::Hammer* h) { hammers.push_back(h); });
    else if (of && of->_singleHammer()) hammers.push_back(of->_singleHammer());
}

Works::Works(g::GameObject* root, g::GameObject* barrel) : found_(std::make_unique<Found>(root, COOP_MUT("barrels_are_not_looked_at") ? nullptr : barrel)) {}
Works::~Works() = default;

// ---- what the save format forgets

namespace {

using Breach = g::BreachLoadingFirearm_BreachLoadingTypes;
using Ejects = g::BreakActionHingePhysical_EjectorType;

/// Before the first Start() of a grenade: that rolls a time from 0 on.
constexpr float kNotStarted = -1e6f;
/// Metres; no player ever goes so far away.
constexpr float kNever = 1e9f;

bool started(g::HandGrenade* n) { return n->timerFuzeTimer() > kNotStarted / 2; }

float unit(float v) { return std::clamp(v, 0.0f, 1.0f); }

void keep_quiet(g::CyclicBoltHandle_BoltHandleLocking* l) {
    if (COOP_MUT("handles_are_heard")) return;
    const bool locked = std::fabs(l->posNrm()) >= l->lockThresholdNrm();
    l->canPlayLockSound() = !locked;
    l->canPlayUnlockSound() = locked;
}

/// The game does this in the Update() of the grenade, which sleeps while it is somebody else's.
void turn_lever(g::HandGrenade* n, float degrees) {
    n->spoonRotation() = degrees;
    if (!alive(n->spoonTransform().get())) return;
    n->spoonTransform()->set_localEulerAngles(n->spoonStartRot() + g::AxisUtils::AxisToVector(n->spoonAxis()) * degrees);
}
void turn_cap(g::HandGrenade_ThreadedCap* cap, float turns) {
    cap->posTurns() = cap->deadzoneCenter() = turns;
    if (!alive(cap->transform().get())) return;
    il2::fast::set_local_position(cap->transform(), cap->startPos() + cap->axis() * (turns * cap->millimetersPerTurn() * 0.001f));
    il2::fast::set_local_rotation(cap->transform(), cap->startRot() * axis_angle(cap->axis(), turns * 6.2831853f));
}

/// In the gun, but not held by its catch.
bool half_in(g::MagazineWell* well) {
    return alive(well->_currentMagazine().get()) && !well->_magazineLocked() && well->_magazineIntegrator();
}

g::RoundData* on(g::MagazineCarrierLifter_RoundCarrier* carrier) {
    auto* rounds = carrier->roundHolder() ? carrier->roundHolder()->_rounds().get() : nullptr;
    return rounds && rounds->size() > 0 ? (*rounds)[0].get() : nullptr;
}

g::RoundData* on(g::CyclicBolt_Breech* breech) {
    auto* rounds = breech->roundHolder() ? breech->roundHolder()->_rounds().get() : nullptr;
    return rounds && rounds->size() > 0 ? (*rounds)[0].get() : nullptr;
}

}  // namespace

/// Null: it does not break open.
g::BreakActionHingePhysical* Works::Found::hinge() const {
    if (!breach || breach->breachLoadingType() > Breach::Derringer) return nullptr;
    g::BreakActionHingePhysical* h = breach->breakActionHinge();
    return h && alive(h->joint().get()) ? h : nullptr;
}

/// The barrel that is pushed forward to load it.
/// Which goods of the store it is one of, as they stand in its definition. 15: none of them.
u8 inventory_of(g::StoreBox* box) {
    constexpr u8 kNone = 15;
    g::StoreDef* def = nullptr;
    if (!box->store()->storeDef().TryGetAsset(def) || !alive(def) || !box->storeSectionID()) return kNone;
    const std::string section = il2::to_utf8(box->storeSectionID().get());
    auto* all = def->inventories().get();
    for (int i = 0; all && i < std::min(all->size(), int(kNone)); i++)
        if ((*all)[i] && il2::to_utf8((*all)[i]->id().get()) == section) return u8(i);
    return kNone;
}

bool for_sale(g::StoreBox* box) { return box->purchasable() && !box->purchased() && alive(box->store().get()); }

Pose Works::Found::way_home(g::StoreBox* box) const {
    if (home_waits) return home;
    g::TeleportHomeIfLeaveVolume* way = box->teleportHome();
    // Before that has started it stands where the store has put it.
    if (!alive(way) || !way->rigidbody()) return il2::fast::pose(object->get_transform());
    return {way->home().position, way->home().rotation};
}

g::DerringerLinearBarrel* Works::Found::slide() const {
    return breach && breach->breachLoadingType() == Breach::DerringerLinearBarrel ? breach->derringerLinearBarrel().get() : nullptr;
}

/// It never says when it goes off. Nobody sets one off that he does not hold, and what is held is looked at in every frame.
void Works::Found::watch(g::TechGrenade* n, double now) {
    if (foreign || to_finish) return;
    if (n->Activated_backing() && !burns) goes_off = float(now + double(n->countdownDuration())), thrown_by = mod::app::self();
    burns = n->Activated_backing();
}

/// A lever that is held down keeps it from burning. Once it burns nothing changes any more: who strikes it away then, or picks it up and throws it
/// on, has not thrown it. Nor has he who strikes it in the moment before, in which it is out of the hand and does not burn yet.
void Works::Found::watch(g::HandGrenade* n) {
    if (foreign || (thrown_by != rep::kNoPeer && n->fuzeEngaged() && !COOP_MUT("who_throws_it_on_has_thrown_it"))) return;
    bool held = false;
    each(n->mainGrab().get(), [&](g::GrabPoint* grip) { held |= grip->holdingHands() && grip->holdingHands()->size() > 0; });
    if (held || thrown_by == rep::kNoPeer || COOP_MUT("who_touches_it_has_thrown_it")) thrown_by = mod::app::self();
}

/// A grenade that burns, or that a hand alone keeps from it.
bool Works::Found::ready() const {
    const auto pulled = [](bool has, g::HandGrenade_Pin* pin) { return has && pin && pin->_pulled(); };
    for (g::HandGrenade* n : grenades)
        if (n->fuzeEngaged() || pulled(n->hasSpoonPin(), n->spoonPin()) || pulled(n->hasSafetyPin(), n->safetyPin()) || (n->hasCap() && n->cap() && n->cap()->detached())) return true;
    return !tech.empty() && burns;
}

void Works::read(u8 part, double now, std::vector<Extra>& out) const {
    Found& f = *found_;
    const size_t before = out.size();
    // What a fresh object has anyway is left out.
    const auto say = [&](What what, size_t index, float value, float fresh = 0) {
        if (value != fresh) out.push_back({part, what, u8(index), value});
    };

    if (f.automatic) {
        size_t i = 0;
        each(f.automatic->boltCatches().get(), [&](g::BoltCatch* c) { say(What::BoltCatch, i++, c->boltHoldOpen() && c->boltHoldOpen()->_isBlocking()); });
        for (i = 0; i < f.breeches.size(); i++) say(What::RoundInExtractor, i, on(f.breeches[i]) && f.breeches[i]->controllingRound());
    }
    for (size_t h = 0; h < f.handles.size(); h++) {
        if (f.handles[h]->handleType() == g::CyclicBoltHandle_HandleType::Charging) say(What::ChargingHandle, h, f.handles[h]->posNrm());  // the others follow the bolt
        size_t i = 0;
        each(f.handles[h]->lockingInteractions().get(), [&](g::CyclicBoltHandle_BoltHandleLocking* l) { say(What::HandleLockedBack, h * 8 + i++, l->posNrm()); });
    }
    for (size_t l = 0; l < f.lifters.size(); l++) {
        size_t i = 0;
        each(f.lifters[l]->roundCarriers().get(), [&](g::MagazineCarrierLifter_RoundCarrier* c) {
            const g::RoundData* r = on(c);
            if (r && const_cast<g::RoundData*>(r)->fired()) say(What::SpentOnLifter, l * 8 + i, float(content::stand_in(const_cast<g::RoundData*>(r)->def().get())), -1);
            i++;
        });
    }
    if (f.breach) {
        g::BreachLoadingFirearm& gun = *f.breach;
        const Breach type = gun.breachLoadingType();
        if (type == Breach::FallingBlock) {
            say(What::BlockPosition, 0, gun.fallingBlock()->PositionNrm_backing());
            say(What::BlockOpen, 0, gun.fallingBlock()->open());
            say(What::BlockEjectorReset, 0, gun.fallingBlock()->ejectorReset());
        } else if (type == Breach::RollingBlock) {
            say(What::BlockPosition, 0, gun.rollingBlock()->PositionNrm_backing());
            say(What::BlockOpen, 0, gun.rollingBlock()->open());
        } else if (type == Breach::TrapdoorRifle) {
            say(What::TrapdoorPosition, 0, gun.trapdoor()->trapdoorIntegrator()->position());
            say(What::TrapdoorOpen, 0, gun.trapdoor()->trapdoorOpen());
        }
        if (g::DerringerLinearBarrel* b = f.slide(); b && !b->Locked_backing()) out.push_back({part, What::BarrelOpen, 0, b->GetBarrelPositionNormalized()});
        // While it is shut it gets ready to eject in every frame.
        if (g::BreakActionHingePhysical* h = f.hinge(); h && !h->get_Locked()) say(What::EjectorSpent, 0, h->ejectorType() != Ejects::Extractor && !h->ejectorOpening());
        say(What::NextBarrel, 0, float(gun.multiBarrelFireIndex()));
    }
    if (f.by_hand) say(What::NextBarrel, 0, float(f.by_hand->multiBarrelFireIndex()));
    if (f.revolver && f.revolver->cylinder()) {
        g::Revolver_RevolverCylinder& c = *f.revolver->cylinder();
        for (int i = 0; c.roundZPos() && i < c.roundZPos()->size(); i++) say(What::RoundHeight, size_t(i), (*c.roundZPos())[i]);
        say(What::CraneUnlocked, 0, c.craneUnlocked());
        say(What::CylinderEjector, 0, c.ejectorPosNrm());
    }

    for (size_t i = 0; i < f.wells.size(); i++) {
        if (!half_in(f.wells[i])) continue;
        if (COOP_MUT("magazines_are_all_the_way_in")) continue;
        out.push_back({part, What::MagazineDepth, u8(i), f.wells[i]->_magazineIntegrator()->position()});
        out.push_back({part, What::MagazineComesOutAt, u8(i), f.wells[i]->_currentMagazineExtractThreshold()});
    }
    for (size_t i = 0; i < f.sockets.size(); i++)
        if (alive(f.sockets[i]->_insertedClip().get())) say(What::ClipDepth, i, f.sockets[i]->_clipPosNrm(), 1);

    for (size_t i = 0; i < f.lasers.size(); i++) say(What::Laser, i, f.lasers[i]->laserEnabled());
    for (size_t i = 0; i < f.wheels.size(); i++) say(What::MagnificationWheel, i, f.wheels[i]->posNrm());
    for (size_t i = 0; i < f.levers.size(); i++) say(What::PrismLever, i, f.levers[i]->posNrm());
    for (size_t i = 0; i < f.tangent_sights.size() && !COOP_MUT("sights_go_back"); i++) say(What::SightRange, i, float(f.tangent_sights[i]->targetIndex()));
    for (size_t i = 0; i < f.bags.size(); i++) say(What::BagOpen, i, f.bags[i]->_open()), say(What::BagHangs, i, f.hangs(i));
    for (size_t i = 0; i < f.darts.size() && !COOP_MUT("darts_fall"); i++) say(What::Stuck, i, f.darts[i]->isStuck());

    for (g::HandGrenade* n : f.grenades) {
        f.watch(n);
        g::HandGrenade_Pin* pins[] = {n->hasSpoonPin() ? n->spoonPin().get() : nullptr, n->hasSafetyPin() ? n->safetyPin().get() : nullptr};
        for (size_t i = 0; i < 2; i++) say(What::PinPulled, i, pins[i] && pins[i]->_pulled());
        if (n->hasCap() && n->cap()) {
            if (n->cap()->detached()) say(What::CapOff, 0, 1);
            else say(What::CapTurns, 0, n->cap()->posTurns());
        }
        if (n->hasSpoon()) {
            if (n->spoonDetached()) say(What::LeverOff, 0, 1);
            else say(What::LeverAngle, 0, n->spoonRotation());
        }
        say(What::RibbonOff, 0, n->hasRibbonPin() && n->ribbonPinDetached());
        if (!n->fuzeEngaged()) continue;
        if (COOP_MUT("fuses_go_out")) continue;
        say(What::FuseBurns, 0, 1);
        const bool waits = f.to_finish || !n->get_enabled();
        if (n->hasTimerFuze()) say(What::GoesOffAt, 0, waits && f.burns ? f.goes_off : float(now + double(n->timerFuzeTimer())));
        if (n->hasImpactFuze()) say(What::ArmedAt, 0, waits && f.burns ? f.armed : float(now + double(n->impactFuzeTimer())));
    }
    for (g::TechGrenade* n : f.tech) {
        f.watch(n, now);
        if (f.burns) say(What::FuseBurns, 0, 1), say(What::GoesOffAt, 0, f.goes_off);
    }
    if (!COOP_MUT("nobody_says_who_has_thrown_it")) say(What::ThrownBy, 0, float(thrown_by()), float(rep::kNoPeer));

    for (g::StoreBox* b : f.boxes) {
        if (!for_sale(b)) continue;
        const int store = stores::number(b->store());
        if (!store) continue;
        out.push_back({part, What::ForSale, u8((store - 1) << 4 | inventory_of(b)), float(b->get_Price())});
        const Pose home = f.way_home(b);
        u8 i = 0;
        for (const float v : {home.p.x, home.p.y, home.p.z, home.q.x, home.q.y, home.q.z, home.q.w}) out.push_back({part, What::Home, i++, v});
    }

    for (g::SosigGun* s : f.enemy_guns) say(What::RoundsLeft, 0, float(s->RoundsLeft_backing()), float(s->_capacity()));
    for (g::SimpleGun* s : f.simple_guns) say(What::RoundsLeft, 0, float(s->curRounds()), float(s->rounds()));

    // One that goes when somebody takes the thing is no quality of it, and ours is switched off (rails.cpp).
    auto* marker = il2::get_component<g::DoNotAutoStore>(f.object);
    say(What::NeverStored, 0, marker && marker->get_enabled() && !marker->DeleteOnGrab() && !COOP_MUT("horseshoes_are_stored"));

    std::stable_sort(out.begin() + ptrdiff_t(before), out.end(), [](const Extra& a, const Extra& b) { return a.what < b.what; });
}

void Works::write(std::span<const Extra> all) {
    for (const Extra& e : all) found_->write(e);
}

void Works::Found::write(const Extra& e) {
    const size_t i = e.index;
    const auto nth = [&](auto& list) -> std::remove_reference_t<decltype(list[0])> { return i < list.size() ? list[i] : nullptr; };
    const bool yes = e.value != 0;
    switch (e.what) {
        case What::BoltCatch: {
            auto* all = automatic ? automatic->boltCatches().get() : nullptr;
            g::BoltCatch* c = all && int(i) < all->size() ? (*all)[int(i)].get() : nullptr;
            if (!c || !c->boltHoldOpen()) return;
            c->boltHoldOpen()->_isBlocking() = yes;
            c->boltHoldOpen()->_wasBlockingPrev() = yes;  // else it clicks
            return;
        }
        case What::RoundInExtractor:
            if (auto* b = nth(breeches)) b->controllingRound() = yes;
            return;
        case What::ChargingHandle:
            if (auto* h = nth(handles)) {
                h->posNrm() = e.value;
                h->posNrmPrev() = e.value * 0.999f;  // it is drawn only where it has moved, and is heard when it has moved fast
                h->canPlayBackSound() = false;
                h->canPlayForwardSound() = true;
            }
            return;
        case What::HandleLockedBack: {
            g::CyclicBoltHandle* h = i / 8 < handles.size() ? handles[i / 8] : nullptr;
            auto* locks = h ? h->lockingInteractions().get() : nullptr;
            g::CyclicBoltHandle_BoltHandleLocking* l = locks && int(i % 8) < locks->size() ? (*locks)[int(i % 8)].get() : nullptr;
            if (!l) return;
            l->posNrm() = l->posNrmPrev() = e.value;
            keep_quiet(l);
            return;
        }
        case What::SpentOnLifter: {
            g::MagazineCarrierLifter* l = i / 8 < lifters.size() ? lifters[i / 8] : nullptr;
            auto* carriers = l ? l->roundCarriers().get() : nullptr;
            g::MagazineCarrierLifter_RoundCarrier* c = carriers && int(i % 8) < carriers->size() ? (*carriers)[int(i % 8)].get() : nullptr;
            g::ItemDef* def = content::item(content::Index(e.value));
            if (!c || !def) return;
            g::RoundData* spent = g::RoundData::New(def);
            spent->fired() = true;
            c->SetRound(spent);
            return;
        }
        case What::BlockPosition:
        case What::BlockOpen:
        case What::BlockEjectorReset:
            if (breach && breach->breachLoadingType() == Breach::FallingBlock) {
                g::FallingBlock& b = *breach->fallingBlock();
                if (e.what == What::BlockPosition && !COOP_MUT("blocks_fall_shut")) b.PositionNrm_backing() = b.oldPositionNrm() = e.value;
                if (e.what == What::BlockOpen) b.open() = yes;
                if (e.what == What::BlockEjectorReset) b.ejectorReset() = yes;
                b.UpdateTransforms();
            } else if (breach && breach->breachLoadingType() == Breach::RollingBlock) {
                g::RollingBlock& b = *breach->rollingBlock();
                if (e.what == What::BlockPosition) b.PositionNrm_backing() = b.oldPositionNrm() = e.value;
                if (e.what == What::BlockOpen) b.open() = yes;
                b.UpdateTransforms();
            }
            return;
        case What::TrapdoorPosition:
        case What::TrapdoorOpen: {
            if (!breach || breach->breachLoadingType() != Breach::TrapdoorRifle) return;
            g::Trapdoor& t = *breach->trapdoor();
            if (e.what == What::TrapdoorPosition) {
                t.trapdoorIntegrator()->position() = t.trapdoorIntegrator()->oldPosition() = e.value;
                t.pastLatchPoint() = e.value > t.trapdoorLeverReleasePosNrm() - 0.001f;  // else it falls shut
            }
            if (e.what == What::TrapdoorOpen) t.trapdoorOpen() = yes;
            t.UpdateTransforms();
            return;
        }
        case What::BarrelOpen:
            if (g::DerringerLinearBarrel* b = slide()) {
                // A new one is not locked yet: settle() has left it so.
                Vec3 at = b->barrelRestPosition(), body = b->barrelPhysicsRestPosition();
                at.z += b->barrelMovement() * e.value;
                body.z += b->barrelMovement() * e.value;
                il2::fast::set_local_position(b->barrel(), at);
                b->physicsBarrelPos() = 0;
                if (COOP_MUT("joined_and_separated")) b->Locked_backing() = false, b->BarrelEnablePhysics();
                if (b->usePhysicsJoint() && alive(b->barrelPhysicsBody().get()))
                    il2::fast::set_position(b->barrelPhysicsBody()->get_transform(), il2::fast::pose(il2::fast::parent(b->barrel())).point(body));
            }
            return;
        case What::EjectorSpent:
            if (g::BreakActionHingePhysical* h = hinge(); h && yes && !h->get_Locked() && !COOP_MUT("throws_it_out_again")) {
                h->ejectorOpening() = false;
                h->ejectorSnapPos() = h->ejectorType() == Ejects::EjectorSnapOpen ? 1.0f : 0.0f;
            }
            return;
        case What::NextBarrel:
            if (breach) breach->multiBarrelFireIndex() = i32(e.value);
            if (by_hand) by_hand->multiBarrelFireIndex() = i32(e.value);
            return;
        case What::RoundHeight: {
            auto* heights = revolver && revolver->cylinder() ? revolver->cylinder()->roundZPos().get() : nullptr;
            if (heights && int(i) < heights->size()) (*heights)[int(i)] = e.value;
            return;
        }
        case What::CraneUnlocked:
            if (revolver && revolver->cylinder()) revolver->cylinder()->craneUnlocked() = yes;
            return;
        case What::CylinderEjector:
            if (revolver && revolver->cylinder()) revolver->cylinder()->ejectorPosNrm() = e.value;
            return;

        case What::MagazineDepth: {
            g::MagazineWell* w = nth(wells);
            if (!w || !alive(w->_currentMagazine().get()) || w->_insertionType() == g::MagazineWell_InsertionType::Snap) return;
            // The game has pushed it in to the end. Above the threshold the catch would take it again, with a click.
            const float depth = std::min(e.value, w->_lockThreshold());
            w->UnlockMagazine();
            w->_unlockedAndInLockArea() = false;
            g::VerletIntegrator& at = *w->_magazineIntegrator();
            at.position() = at.oldPosition() = w->_magazinePosPrev() = depth;
            at.velocity() = at.acceleration() = 0;
            w->UpdateMagazineTransform(true);
            return;
        }
        case What::MagazineComesOutAt:
            if (auto* w = nth(wells)) w->_currentMagazineExtractThreshold() = e.value;
            return;
        case What::ClipDepth:
            if (auto* s = nth(sockets); s && alive(s->_insertedClip().get())) {
                s->_clipPosNrm() = e.value;
                s->_canPlaySeatSound() = true;  // when it goes all the way in
            }
            return;

        case What::Laser:
            if (auto* l = nth(lasers)) {
                l->laserEnabled() = yes;
                l->UpdateLaserEnabledState();
            }
            return;
        case What::MagnificationWheel:
            if (auto* w = nth(wheels)) w->posNrm() = e.value;
            return;
        case What::PrismLever:
            if (auto* l = nth(levers)) l->posNrm() = e.value;
            return;
        case What::SightRange:
            if (auto* s = nth(tangent_sights)) s->targetIndex() = i32(e.value);
            return;
        case What::BagOpen:
            // SetOpen() also counts it for my player.
            if (auto* b = nth(bags)) b->_open() = yes, b->UpdateOpenObjects();
            return;
        case What::BagHangs:
            // Not for the game before it is somebody's: it lets go of one that my player is not near.
            hung_up.resize(bags.size());
            if (size_t(i) < bags.size()) hung_up[size_t(i)] = yes;
            return;
        case What::Stuck:
            if (auto* d = nth(darts)) {
                d->isStuck() = yes;
                if (alive(d->interactable().get())) d->interactable()->get_virtualRigidbody()->get_Rigidbody()->set_isKinematic(yes);
            }
            return;

        case What::PinPulled: {
            g::HandGrenade* n = grenades.empty() ? nullptr : grenades[0];
            g::HandGrenade_Pin* pin = !n ? nullptr : i == 0 ? n->spoonPin().get() : n->safetyPin().get();
            if (!pin) return;
            // Not the game's way: that puts the pin into the hand that has pulled it.
            pin->_pulled() = yes;
            if (alive(pin->objectUnpulled().get())) il2::fast::set_active(pin->objectUnpulled(), !yes);
            return;
        }
        case What::CapTurns:
            if (!grenades.empty() && grenades[0]->cap()) turn_cap(grenades[0]->cap(), e.value);
            return;
        case What::CapOff: {
            g::HandGrenade_ThreadedCap* cap = grenades.empty() ? nullptr : grenades[0]->cap().get();
            if (!cap) return;
            cap->detached() = yes;
            if (alive(cap->objectAttached().get())) il2::fast::set_active(cap->objectAttached(), !yes);
            return;
        }
        case What::LeverAngle:
            if (!grenades.empty()) turn_lever(grenades[0], e.value);
            return;
        case What::LeverOff:
            if (grenades.empty()) return;
            grenades[0]->spoonDetached() = yes;
            if (alive(grenades[0]->spoonTransform().get())) il2::fast::set_active(grenades[0]->spoonTransform()->get_gameObject(), !yes);
            return;
        case What::RibbonOff:
            if (grenades.empty()) return;
            grenades[0]->ribbonPinDetached() = yes;
            if (alive(grenades[0]->ribbonPinObjectAttached().get())) il2::fast::set_active(grenades[0]->ribbonPinObjectAttached(), !yes);
            return;
        case What::FuseBurns:
            burns = to_finish = yes;
            if (grenades.empty()) return;
            // EngageFuze() makes a sound.
            grenades[0]->fuzeEngaged() = yes;
            grenades[0]->timerFuzeTimer() = kNotStarted;
            // Nobody can put a burning one away.
            if (yes && alive(grenades[0]->storable().get())) il2::destroy(grenades[0]->storable());
            return;
        case What::GoesOffAt: goes_off = e.value; return;
        case What::ArmedAt: armed = e.value; return;
        case What::ThrownBy: thrown_by = e.value >= 0 && e.value < float(rep::kMaxPeers) ? rep::PeerId(e.value) : rep::kNoPeer; return;

        case What::RoundsLeft:
            if (!enemy_guns.empty()) enemy_guns[0]->RoundsLeft_backing() = i32(e.value);
            if (!simple_guns.empty()) {
                simple_guns[0]->curRounds() = i32(e.value);
                simple_guns[0]->UpdateDisplay();
            }
            return;

        case What::NeverStored: il2::add_component<g::DoNotAutoStore>(object)->DeleteOnGrab() = false; return;

        case What::ForSale: {
            g::Store* store = stores::store((e.index >> 4) + 1);
            // Without its store it would count as paid for.
            if (boxes.empty() || !alive(store)) il2::fail("there is no store %d for a box", (e.index >> 4) + 1);
            boxes[0]->store() = store;
            boxes[0]->customPrice() = i32(e.value);
            g::StoreDef* def = nullptr;
            const int goods = e.index & 15;
            if (store->storeDef().TryGetAsset(def) && alive(def) && def->inventories() && goods < def->inventories()->size()) boxes[0]->storeSectionID() = (*def->inventories())[goods]->id().get();
            boxes[0]->UpdatePriceDisplay();
            return;
        }
        case What::Home: {
            float* const parts[] = {&home.p.x, &home.p.y, &home.p.z, &home.q.x, &home.q.y, &home.q.z, &home.q.w};
            if (i >= std::size(parts)) return;
            *parts[i] = e.value;
            home_waits = i + 1 == std::size(parts) && !COOP_MUT("home_is_where_it_was_built");
            return;
        }
        default: return;
    }
}

void Works::settle(std::span<const Extra> to_come) {
    Found& f = *found_;
    if (f.selector && f.selector->moving_backing() && !COOP_MUT("the_selector_goes_on")) {
        const g::SelectorSwitch_SelectorState to = f.selector->targetState_backing();
        f.selector->position() = f.selector->PositionForState(to);
        f.selector->state_backing() = to;
        f.selector->movingLerp_backing() = 1;
        f.selector->moving_backing() = false;
        f.selector->UpdateTransform();
    }
    // What is open or locked has been so for a while and is not heard.
    for (g::CyclicBoltHandle* h : f.handles) each(h->lockingInteractions().get(), keep_quiet);
    for (g::DustCover* c : f.covers) {
        c->canPlayOpenSound() = c->posNrm() < 0.5f;
        c->canPlayCloseSound() = c->posNrm() > 0.5f;
    }
    for (g::StripperClipSocket* s : f.sockets) s->_canPlaySeatSound() = COOP_MUT("clips_are_heard");
    // The rounds are put in before it is locked, and would be loose until its first frame.
    for (g::RevolverSpeedloader* l : f.loaders)
        each(l->_roundSlots().get(), [&](g::RevolverSpeedloader_RoundSlot* s) { s->_roundLocked() = s->_speedloaderLockedPrev() = l->_targetLockPosNrm() > 0.5f; });
    if (g::BreakActionHingePhysical* h = f.hinge()) {
        const float angle = h->GetHingeAngle();
        // A new gun is open and shuts itself in its first frame, with a click.
        if (!h->get_Locked() && std::fabs(angle) < 2 && !COOP_MUT("new_guns_click")) h->Lock();
        const bool open = !h->get_Locked(), lever = open && h->releaseLeverStaysOpen();
        h->HingePositionNormalized_backing() = open ? unit(angle / h->maxAngle()) : 0;
        h->ReleaseLeverPosition_backing() = lever;
        h->ReleaseLeverAnimPosition_backing() = lever && h->releaseLeverAnimationStaysOpen() && h->releaseLeverReachTime() <= 0;
        if (open) {
            // Else it is being opened just now: that is heard, cocks the hammer of some and throws out what is in it.
            h->passedOpenThreshold() = true;
            h->oldHingeAngle() = angle;
            h->oldHingeAnglePositive() = std::fabs(angle);
            if (COOP_MUT("is_opened_once_more")) h->passedOpenThreshold() = false, h->oldHingeAnglePositive() = 0;
            h->ejectorOpening() = h->ejectorType() != Ejects::Extractor;
            h->ejectorSnapPos() = h->ejectorType() == Ejects::EjectorSnapOpen ? 0.0f : 1.0f;
        }
    }
    // Not to be opened again right away: whatever is joined and separated within one frame has no body in the next one.
    const bool stays_open = std::any_of(to_come.begin(), to_come.end(), [](const Extra& e) { return e.what == What::BarrelOpen; }) && !COOP_MUT("joined_and_separated");
    if (g::DerringerLinearBarrel* b = f.slide(); b && !b->Locked_backing() && !stays_open && !COOP_MUT("the_slide_clicks")) {
        // The same: this is Lock() without the click.
        b->Locked_backing() = true;
        if (b->usePhysicsJoint()) {
            b->physicsBarrelPos() = -1;
            b->BarrelDisablePhysics();
            b->joint()->ResetToLockedPose();
        }
        il2::fast::set_local_position(b->barrel(), b->barrelRestPosition());
    }
}

bool Works::finish(double now) {
    Found& f = *found_;
    if (f.home_waits) {
        g::StoreBox* box = f.boxes[0];
        g::TeleportHomeIfLeaveVolume* way = box->teleportHome();
        if (for_sale(box) && (!alive(way) || !way->rigidbody())) return false;  // it is asleep, or its first frame is still to come
        if (alive(way)) way->home() = {f.home.p, normalized(f.home.q)};
        f.home_waits = false;
    }
    if (!f.to_finish) return true;
    if (!f.grenades.empty()) {
        g::HandGrenade* n = f.grenades[0];
        if (!started(n) || !n->get_enabled()) return false;  // it is asleep, or its first frame is still to come
        if (!COOP_MUT("the_fuse_begins_anew")) n->timerFuzeTimer() = std::max(0.05f, float(double(f.goes_off) - now));
        n->impactFuzeTimer() = std::max(0.0f, float(double(f.armed) - now));
    } else if (!f.tech.empty()) {
        g::TechGrenade* n = f.tech[0];
        if (!n->activateInput() || !il2::fast::active_in_hierarchy(n->get_gameObject())) return false;
        // Of somebody else's it only blinks and beeps; it is `exploded` already.
        n->countdownDuration() = std::max(0.05f, float(double(f.goes_off) - now));
        n->Activate();
    }
    f.to_finish = false;
    return true;
}

// ---- has it changed?

void Works::look(Reading& r, double now) const {
    Found& f = *found_;
    r.part("chambers");
    for (g::Chamber* c : f.chambers) r.rounds(c->roundHolder());
    r.part("bolt");
    for (g::CyclicBolt* b : f.bolts) r.position(b->posNrm());
    for (g::CyclicBolt_Breech* b : f.breeches) {
        r.rounds(b->roundHolder());
        r.exact(on(b) && b->controllingRound());
    }
    if (f.automatic) {
        each(f.automatic->boltCatches().get(), [&](g::BoltCatch* c) { r.exact(c->boltHoldOpen() && c->boltHoldOpen()->_isBlocking()); });
        if (g::FireControlGroup* fcg = f.automatic->fireControlGroup()) {
            r.part("trigger group");
            if (fcg->hammer()) r.position(fcg->hammer()->posNrm());
            r.exact(fcg->hammerCanFire());
            r.exact(fcg->strikerDisconnected());
            if (fcg->selectors()) each(fcg->selectors()->selectors().get(), [&](g::FireControlGroup_FCGSelector* s) { r.position(s->targetPosNrm()); });
        }
    }
    if (f.by_hand && f.by_hand->boltAction()) {
        g::BoltAction& b = *f.by_hand->boltAction();
        r.position(b.boltPullNrm_backing());
        r.position(b.boltUnlockNrm_backing());
        r.position(b.hammerPositionNrm_backing());
        each(b.breeches().get(), [&](g::BoltAction_BoltActionBreech* k) {
            r.rounds(k->roundHolder());
            r.exact(k->controllingRound());
        });
        r.exact(u64(f.by_hand->multiBarrelFireIndex()));
    }
    r.part("hammer or selector");
    // The barrel of some cocks them on its way down, and until it is far enough they follow it up and down.
    g::BreakActionHingePhysical* hinge = f.hinge();
    const bool pulled = hinge && !hinge->get_Locked() && f.breach->breakActionCocksHammer() && !COOP_MUT("hammers_follow_the_barrel");
    for (g::Hammer* h : f.hammers) pulled ? r.loose(h->_posNrm()) : r.position(h->_posNrm());
    if (f.selector) r.exact(u64(f.selector->moving_backing() ? f.selector->targetState_backing() : f.selector->state_backing()));
    r.part("how far it is open");
    if (f.breach) {
        g::BreachLoadingFirearm& gun = *f.breach;
        const Breach type = gun.breachLoadingType();
        r.exact(u64(gun.multiBarrelFireIndex()));
        if (type == Breach::FallingBlock) {
            g::FallingBlock& b = *gun.fallingBlock();
            r.position(b.PositionNrm_backing()), r.exact(b.open()), r.exact(b.ejectorReset());
        } else if (type == Breach::RollingBlock) {
            g::RollingBlock& b = *gun.rollingBlock();
            r.position(b.PositionNrm_backing()), r.exact(b.open());
        } else if (type == Breach::TrapdoorRifle) {
            r.loose(gun.trapdoor()->trapdoorIntegrator()->position()), r.exact(gun.trapdoor()->trapdoorOpen());
        } else if (g::DerringerLinearBarrel* b = f.slide()) {
            r.exact(b->Locked_backing());
            r.loose(b->Locked_backing() ? 0 : b->GetBarrelPositionNormalized());
        } else if (g::BreakActionHingePhysical* h = f.hinge()) {
            const bool open = !h->get_Locked();
            r.exact(open);
            r.loose(open && h->ejectorType() != Ejects::Extractor && !h->ejectorOpening());  // it gets ready again when it is almost shut
            r.loose(open ? h->HingePositionNormalized_backing() : 0);
        }
    }
    r.part("cylinder");
    if (f.revolver && f.revolver->cylinder()) {
        g::Revolver_RevolverCylinder& c = *f.revolver->cylinder();
        r.position(f.revolver->hammerPosNrm());
        r.loose(c.cylinderPosNrm());
        r.loose(c.cranePosNrm());
        r.exact(c.craneUnlocked());
        r.position(c.ejectorPosNrm());
        for (int i = 0; c.roundZPos() && i < c.roundZPos()->size(); i++) r.loose((*c.roundZPos())[i] * 20);  // of 5 cm
    }
    r.part("charging handle");
    for (g::CyclicBoltHandle* h : f.handles) {
        if (h->handleType() == g::CyclicBoltHandle_HandleType::Charging) r.loose(h->posNrm());  // slides back when the bolt does not hold it
        each(h->lockingInteractions().get(), [&](g::CyclicBoltHandle_BoltHandleLocking* l) { r.position(l->posNrm()); });
    }
    r.part("lifter");
    for (g::MagazineCarrierLifter* l : f.lifters) {
        r.position(l->posNrm());
        r.position(l->animPosNrm());
        r.position(l->rearwardForwardT());
        each(l->roundCarriers().get(), [&](g::MagazineCarrierLifter_RoundCarrier* c) { r.rounds(c->roundHolder()); });
    }
    r.part("rounds");
    for (g::Magazine* m : f.magazines)
        if (!COOP_MUT("rounds_do_not_count")) r.rounds(m->roundHolder());
    for (g::StripperClip* c : f.clips) r.rounds(c->_roundHolder());
    for (g::RevolverSpeedloader* l : f.loaders) {
        r.exact(l->_lockPosNrm() > 0.5f);
        each(l->_roundSlots().get(), [&](g::RevolverSpeedloader_RoundSlot* s) { r.rounds(s->_roundHolder()); });
    }
    for (g::Round* one : f.rounds) r.round(one->roundData());

    r.part("magazine well");
    for (g::MagazineWell* w : f.wells) {
        r.exact(w->_currentMagazine().get());
        r.exact(w->_magazineLocked());
        r.loose(half_in(w) ? w->_magazineIntegrator()->position() : 1);
    }
    for (g::StripperClipSocket* s : f.sockets) {
        r.exact(s->_insertedClip().get());
        r.loose(alive(s->_insertedClip().get()) ? s->_clipPosNrm() : 1);
    }
    r.part("attachments");
    for (g::AttachmentMount* m : f.mounts) {
        auto* on = m->MountedAttachments().get();
        r.exact(u64(on ? on->size() : 0));
        for (int i = 0; on && i < on->size(); i++) {
            g::Attachment* a = (*on)[i];
            if (!a) continue;
            const g::Attachment_MountedState& s = a->_mountState();
            r.exact(static_cast<const void*>(a));
            r.exact(u64(u32(s.MountIndex)) << 32 | u32(s.AttachPointIndex));
            r.exact(s.RailFlipped);
            r.position(s.RailPosition);
            r.position(s.ThreadedTurns);
        }
    }
    for (g::QDMuzzleInteraction* q : f.quick_detach)
        if (q->threadedComponent()) r.position(q->threadedComponent()->turns());
    r.part("stock or dust cover");
    for (g::FoldingStock* s : f.folding_stocks)
        if (s->_stockSim()) r.position(s->_stockSim()->position());
    for (g::AdjustableStock* s : f.stocks) r.position(s->collapsibleStockPos());
    for (g::DustCover* c : f.covers) r.position(c->posNrm());
    r.part("sights");
    for (g::FoldingSight* s : f.folding_sights) r.position(s->targetFoldedPosNrm());
    for (g::TangentSight* s : f.tangent_sights) r.exact(u64(u32(s->targetIndex())) << 32 | u32(s->curIndex()));
    for (g::Scope* s : f.scopes) {
        r.exact(u64(u32(s->_reticleIndex())) << 32 | u32(s->_reticleColorIndex()));
        r.exact(u64(u32(s->_reticleIntensityIndex())));
        r.degrees(s->_manualWindageElevationDegrees().x * 100);
        r.degrees(s->_manualWindageElevationDegrees().y * 100);
    }
    for (g::ScopeMagnificationWheel* w : f.wheels) r.position(w->posNrm());
    for (g::ScopeRotatingPrismLever* l : f.levers) r.position(l->posNrm());
    for (g::ReflexSight* s : f.sights) {
        r.exact(u64(u32(s->_reticleIndex())) << 32 | u32(s->_reticleColorIndex()));
        r.exact(u64(u32(s->_reticleIntensityIndex())));
        r.degrees(s->_windageElevationDegrees().x * 100);
        r.degrees(s->_windageElevationDegrees().y * 100);
    }
    for (g::LaserAttachment* l : f.lasers) r.exact(l->laserEnabled());
    for (g::MenuToggleableVisuals* v : f.visuals) r.position(v->_interpPosEnd());
    for (g::Flagtachment* one : f.flags) r.exact(u64(one->_textureIndex()));

    r.part("what is stored in it");
    for (g::Pocket* p : f.pockets) {
        r.exact(p->m_storage().storableRoot.get());
        r.exact(p->m_spawnLocked());
        r.exact(p->m_harnessed().get());
    }
    for (g::GridStorage* s : f.grids) {
        auto* in = s->allStored().get();
        r.exact(u64(in ? in->size() : 0));
        for (int i = 0; in && i < in->size(); i++)
            if (g::GridStorage_GridStored* one = (*in)[i]) r.exact(one->root().get());
    }
    for (size_t i = 0; i < f.bags.size(); i++) r.exact(f.bags[i]->_open()), r.exact(f.hangs(i));
    for (g::StoreBox* b : f.boxes) r.contents(b->contents()), r.exact(u64(b->contentsQuantity())), r.exact(b->purchased());

    r.part("fuse, dart or toy");
    for (g::HandGrenade* n : f.grenades) {
        f.watch(n);
        r.exact(n->hasSpoonPin() && n->spoonPin()->_pulled());
        r.exact(n->hasSafetyPin() && n->safetyPin()->_pulled());
        r.exact(n->hasCap() && n->cap()->detached());
        r.position(n->hasCap() && !n->cap()->detached() ? n->cap()->posTurns() : 0);
        r.exact(n->spoonDetached());
        r.degrees(n->spoonDetached() ? 0 : n->spoonRotation());
        r.exact(n->ribbonPinDetached());
        r.exact(n->fuzeEngaged());
    }
    for (g::TechGrenade* n : f.tech) f.watch(n, now), r.exact(f.burns);
    if (f.ready()) r.exact(u64(f.thrown_by));
    for (g::Stickable* d : f.darts) r.exact(d->isStuck());
    for (g::SosigGun* s : f.enemy_guns) r.exact(u64(s->RoundsLeft_backing()));
    for (g::SimpleGun* s : f.simple_guns) r.exact(u64(s->curRounds()));
}

bool Works::at_rest() const {
    const Found& f = *found_;
    const auto moves = [](float v) { return std::fabs(v) > 0.01f; };
    for (g::CyclicBolt* b : f.bolts)
        if (moves(b->velNrm())) return false;
    for (g::CyclicBoltHandle* h : f.handles)
        // One with a lever of its own goes on pulling while that holds it.
        if (h->handleType() == g::CyclicBoltHandle_HandleType::Charging && !h->hasReleaseLever() && h->posNrm() > 0 && moves(h->velNrm())) return false;
    if (g::FireControlGroup* fcg = f.automatic ? f.automatic->fireControlGroup().get() : nullptr) {
        if (fcg->hammer() && fcg->hammer()->posNrm() != fcg->hammer()->posNrmPrev()) return false;
        bool turns = false;
        // The one that a safety in the grip moves is always where it is going to, also half-way.
        if (fcg->selectors())
            each(fcg->selectors()->selectors().get(), [&](g::FireControlGroup_FCGSelector* s) {
                turns |= s->posNrm() != s->targetPosNrm() || (s->posNrm() != std::round(s->posNrm()) && !COOP_MUT("grips_are_let_go_of_at_once"));
            });
        if (turns) return false;
    }
    for (g::MagazineWell* w : f.wells)
        if (half_in(w) && moves(w->_magazineIntegrator()->velocity())) return false;
    if (f.revolver && f.revolver->cylinder()) {
        g::Revolver_RevolverCylinder& c = *f.revolver->cylinder();
        if (moves(c.cylinderVelRad()) || (!c.craneUnlocked() && c.cranePosNrm() > 0)) return false;
    }
    if (f.breach) {
        const Breach type = f.breach->breachLoadingType();
        if (type == Breach::RollingBlock && f.breach->rollingBlock()->animating_backing()) return false;
        if (type == Breach::FallingBlock && f.breach->fallingBlock()->leverAnimating()) return false;
        // It shuts itself in the next frame, as every new one does.
        if (g::BreakActionHingePhysical* h = f.hinge(); h && !h->get_Locked() && std::fabs(h->GetHingeAngle()) < 2) return false;
        if (g::DerringerLinearBarrel* b = f.slide(); b && !b->Locked_backing() && b->GetBarrelPositionNormalized() < 0.1f) return false;
    }
    return !(f.selector && f.selector->moving_backing());
}

bool Works::foreign() const { return found_->foreign; }
rep::PeerId Works::thrown_by() const { return found_->ready() ? found_->thrown_by : rep::kNoPeer; }
bool Works::hangs() const {
    for (size_t i = 0; i < found_->bags.size(); i++)
        if (found_->hangs(i)) return true;
    return false;
}

namespace {

/// What the game shows at a bag that hangs in the air, the lock and its weight, and the weight also while a hand has it: for whoever can reach it, as at one's own. They ask the bag
/// itself whether it does, and a friend's does so only on his machine; so here they ask one that is no object of the scene and always does.
void show_signs(g::Bag* bag, bool weight, bool lock) {
    static auto& hanging = *new il2::Handle<g::Bag>;
    if (!hanging.get()) {
        hanging = reinterpret_cast<g::Bag*>(il2::allocate(g::Bag::il2_class));
        hanging->_worldLocked() = true;
    }
    for (g::BackpackWorldLockedDisplay* one : *il2::get_components<g::BackpackWorldLockedDisplay>(bag->get_gameObject(), il2::kChildren | il2::kInactiveToo)) one->_backpack() = lock ? hanging.get() : bag;
    for (g::BackpackCarryWeightDisplay* one : *il2::get_components<g::BackpackCarryWeightDisplay>(bag->get_gameObject(), il2::kChildren | il2::kInactiveToo)) one->_backpack() = weight ? hanging.get() : bag;
}

}  // namespace

void Works::Found::show_all_signs() {
    signs.resize(bags.size());
    hung_up.resize(bags.size());
    for (size_t i = 0; i < bags.size(); i++) {
        std::pair<bool, bool> wanted{foreign && hung_up[i], foreign && hung_up[i]};
        if (i == 0 && foreign && his.on) wanted = {his.held || his.fixed, his.fixed};
        if (COOP_MUT("hanging_bags_have_no_signs") || (COOP_MUT("the_weight_is_not_his") && his.on)) wanted = {};
        if (wanted != signs[i]) show_signs(bags[i], wanted.first, wanted.second);
        signs[i] = wanted;
    }
}

g::Bag* Works::bag() const { return found_->bags.empty() ? nullptr : found_->bags[0]; }

bool Works::opened(Opened& out) const {
    g::Bag* b = bag();
    if (!b) return false;
    // While it moves the game counts it as open.
    out.open = b->animating() && !COOP_MUT("it_is_open_until_it_is_shut") ? b->animatingDir() : b->_open();
    out.fixed = out.open && found_->hangs(0);
    return true;
}

/// As Bag.SetOpen does it, but without its sound, which is heard from him, and without counting it for my player.
void Works::show_open(const Opened& now, bool held, bool at_once) {
    Found& f = *found_;
    g::Bag* b = bag();
    if (!b) return;
    f.his.on = true;
    f.his.held = held;
    f.his.fixed = now.fixed;
    f.show_all_signs();
    if (at_once) f.his.goes = 0, f.his.at = now.open;
    if (now.open) {
        if (!b->_open()) {
            if (!at_once) f.his.goes = 1, f.his.at = 0;
            b->_open() = true;
            b->UpdateOpenObjects();
            if (!at_once) b->Bounce(1);
        } else if (f.his.goes < 0) {
            f.his.goes = 1;
        }
    } else if (b->_open() && !at_once) {
        if (f.his.goes == 0) f.his.at = 1, b->Bounce(0.5f);
        f.his.goes = -1;
    } else if (b->_open()) {
        b->_open() = false;
        b->UpdateOpenObjects();
    }
    b->EvaluateAnimation(f.his.at);
}

bool Works::folds() const { return found_->his.goes != 0; }

bool Works::fold(float dt) {
    Found& f = *found_;
    g::Bag* b = bag();
    if (!b || f.his.goes == 0) return false;
    f.his.at = clamp(f.his.at + float(f.his.goes) * dt / g::Bag::animDuration, 0.0f, 1.0f);
    b->EvaluateAnimation(f.his.at);
    if (f.his.goes > 0 ? f.his.at < 1 : f.his.at > 0) return true;
    if (f.his.goes < 0) b->_open() = false, b->UpdateOpenObjects();
    f.his.goes = 0;
    return false;
}

void Works::in_no_hand() {
    Found& f = *found_;
    if (!f.his.on) return;
    // It has been put away in the middle of that.
    if (g::Bag* b = bag(); b && f.his.goes != 0) {
        f.his.at = f.his.goes > 0;
        f.his.goes = 0;
        if (b->_open() != (f.his.at > 0)) b->_open() = f.his.at > 0, b->UpdateOpenObjects();
        b->EvaluateAnimation(f.his.at);
    }
    f.his.on = f.his.held = f.his.fixed = false;
    f.show_all_signs();
}

void Works::bag_is(bool open, bool hangs, bool held) {
    Found& f = *found_;
    g::Bag* b = bag();
    if (!b) return;
    f.hung_up.resize(f.bags.size());
    f.hung_up[0] = hangs && !COOP_MUT("hanging_bags_fall");
    if (!held && b->_open() != open) {
        b->_open() = open;
        b->UpdateOpenObjects();
        b->EvaluateAnimation(open);
    }
    f.show_all_signs();
}

void Works::arm(bool mine, double now) {
    Found& f = *found_;
    const bool was_foreign = f.foreign;
    for (g::HandGrenade* n : f.grenades) {
        if (!mine && n->fuzeEngaged() && n->get_enabled() && started(n) && !f.to_finish) {
            f.goes_off = float(now + double(n->timerFuzeTimer()));
            f.armed = float(now + double(n->impactFuzeTimer()));
            f.burns = f.to_finish = true;
        }
        if (COOP_MUT("everybody_has_a_bomb")) continue;
        if (mine == was_foreign) n->detonated() = !mine;
        // Without its Update() the lever stays on and the fuse waits: they belong to the one who has thrown it.
        n->set_enabled(mine);
    }
    for (g::TechGrenade* n : f.tech) {
        f.watch(n, now);
        if (mine == was_foreign && !COOP_MUT("everybody_has_a_tech_bomb")) n->exploded() = !mine;
        if (f.burns && !n->Activated_backing() && !COOP_MUT("sleep_puts_it_out")) f.to_finish = true;  // it has been asleep
    }
    f.foreign = !mine;
    f.hung_up.resize(f.bags.size());
    for (size_t i = 0; i < f.bags.size() && !COOP_MUT("hanging_bags_fall"); i++) {
        g::Bag* b = f.bags[i];
        if (mine ? !f.hung_up[i] : !b->_worldLocked()) continue;
        f.hung_up[i] = !mine;
        auto* storable = b->_storable().get();
        if (mine && alive(storable) && storable->get_IsInStorage()) continue;
        // As the game does it, but without its sound.
        b->_worldLocked() = mine;
        if (auto* w = il2::get_component<g::Wearable>(b)) each(w->colliders().get(), [&](g::Collider* c) { c->set_enabled(!mine); });
        if (auto* grip = b->_interactable().get(); mine && alive(grip) && !grip->get_IsBeingHeld()) grip->get_Rigidbody()->set_isKinematic(true);
    }
    if (mine) in_no_hand();
    f.show_all_signs();
    if (mine != was_foreign || COOP_MUT("bags_shut_and_magazines_fall")) return;
    // My player is not the one whom a bag watches: too far from him it shuts itself, and lets go of the place where it hangs.
    if (!mine) f.closes_at.assign(f.bags.size(), kNever), f.drops_free.assign(f.wells.size(), false);
    for (size_t i = 0; i < f.bags.size(); i++) {
        std::swap(f.bags[i]->autoCloseDistance(), f.closes_at[i]);
    }
    // A magazine that is not all the way in stays where it is.
    for (size_t i = 0; i < f.wells.size(); i++) {
        const bool now_free = f.drops_free[i];
        f.drops_free[i] = f.wells[i]->_dropFree();
        f.wells[i]->_dropFree() = now_free;
    }
}

}  // namespace coop::items
