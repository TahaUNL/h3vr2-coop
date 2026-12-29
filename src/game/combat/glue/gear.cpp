// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/FMODUnity/EventDescription.layout.hpp"
#include "gen/FMODUnity/EventReference.hpp"
#include "gen/FMODUnity/RuntimeManager.hpp"
#include "gen/Footlong.Content.Definitions/AudioProfileGunShot.hpp"
#include "gen/Footlong.Content.Definitions/ItemDb.hpp"
#include "gen/Footlong.Content.Definitions/ItemDef.hpp"
#include "gen/Footlong.Content.Definitions/ItemFirearmDef.hpp"
#include "gen/Footlong.Content.Definitions/ItemRoundDef.hpp"
#include "gen/Footlong.Content.Definitions/ItemSosigHoldableDef.hpp"
#include "gen/Footlong.Content.Definitions/MuzzleVFXProfile.hpp"
#include "gen/Footlong.Content.Definitions/ProjectileDefinition.hpp"
#include "gen/Footlong.Content.Definitions/RoundTypeDef.hpp"
#include "gen/Footlong.Content.Definitions/TagFirearmType.hpp"
#include "gen/Footlong.Content.Definitions/VisualEffectDef.hpp"
#include "gen/Footlong.Content.System/ExternalReference_1.hpp"
#include "gen/Footlong/Barrel.hpp"
#include "gen/Footlong/ChaffExplosion.hpp"
#include "gen/Footlong/CleanseExplosion.hpp"
#include "gen/Footlong/CryoExplosion.hpp"
#include "gen/Footlong/FirearmBase.hpp"
#include "gen/Footlong/GravSinkExplosion.hpp"
#include "gen/Footlong/MuzzleDevice.hpp"
#include "gen/Footlong/PowerupCapsule.hpp"
#include "gen/Footlong/SimpleGun.hpp"
#include "gen/Footlong/SosigGun.hpp"
#include "gen/Footlong/SosigHoldable.hpp"
#include "gen/Footlong/SosigMeleePlayerHitter.hpp"
#include "gen/Footlong/StunExplosion.hpp"
#include "gen/Footlong/VoltExplosion.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/mscorlib/ReadOnlyCollection.hpp"
#include "il2/il2.hpp"

#include "game/combat/glue/gear.hpp"
#include "game/combat/glue/try_to.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <set>
#include <type_traits>

#include "base/log.hpp"
#include "base/mutation.hpp"

namespace coop::combat::glue {

namespace {
constexpr double kKept = 30;  // seconds
}

bool is_none(const ::game::EventReference& e) {
    return e.Guid.Data1 == 0 && e.Guid.Data2 == 0 && e.Guid.Data3 == 0 && e.Guid.Data4 == 0;
}

static_assert(sizeof(sound::Event::id) == sizeof(::game::EventReference));

sound::Event event_of(const ::game::EventReference& reference) {
    sound::Event e;
    std::memcpy(e.id.data(), &reference, sizeof reference);
    return e;
}
::game::EventReference reference_to(const sound::Event& e) {
    ::game::EventReference reference;
    std::memcpy(&reference, e.id.data(), sizeof reference);
    return reference;
}

/// ItemDef.GetProperty throws when there is none.
template <class P>
P* property(::game::ItemDef* definition) {
    P* found = nullptr;
    return definition && definition->TryGetProperty(found) ? found : nullptr;
}

namespace {
/// The game's pool keeps what it has made of a flash until the scene ends, and takes it for the next shot. Without the prefabs
/// that would be a flash without a mesh, so these stay in memory from the first gun on: all guns of the game have the same one.
void keep(::game::MuzzleVFXProfile* flash) {
    static auto& kept = *new std::vector<il2::Handle<::game::MuzzleVFXProfile>>;
    if (std::any_of(kept.begin(), kept.end(), [&](const auto& k) { return k.live() == flash; })) return;
    flash->BeginLoadingAllPrefabs();
    kept.emplace_back(flash);
}

/// What is heard of this sound when another player makes it. `instead`: of one that the mod does not know.
::game::EventReference of_others(const ::game::EventReference& own, sound::Event instead = {}) {
    if (is_none(own)) return own;
    const bool known = sound::is_known(event_of(own)) || COOP_MUT("a_strange_gun_fires_in_my_hand");
    const ::game::EventReference theirs = reference_to(known ? sound::for_others(event_of(own)) : instead);
    // Another build of the game may not have it, and would write an error with every shot.
    ::game::EventDescription description{};
    if (!is_none(theirs) && ::game::RuntimeManager::TryGetEventDescription(theirs, description)) return theirs;
    // Kinds are read anew in every world, and what the build lacks it lacks for good.
    static auto& said = *new std::set<std::string>;
    const std::string name = sound::name_of(event_of(own));
    if (said.insert(name).second || COOP_MUT("every_world_warns_again"))
        COOP_WARN("combat: this build of the game has no %s for somebody else's hand: such shots are seen and not heard", name.c_str());
    return {};
}
}  // namespace

Kind::Kind(Item item) : item_(item), prefab_(item) {}

Kind::~Kind() {
    // Each request of read() is given back once. When the definition itself is gone, so is what it had loaded.
    try_to("give back a sound", [&] {
        if (auto* s = sound_.live())
            for (const ::game::EventReference& shot : shots_of_others_) s->ReleaseSampleData(shot);
    });
    try_to("give back an effect", [&] {
        if (auto* e = effect_.live()) e->ReleasePrefab();
    });
}

::game::AudioProfileGunShot* Kind::sound() const { return sound_.live(); }
::game::VisualEffectDef* Kind::crush_effect() const { return effect_.live(); }

bool Kind::ready() {
    if (read_) return true;
    if (!prefab_.ready()) return false;
    read_ = true;
    read();
    return true;
}

void Kind::read() {
    ::game::GameObject* prefab = prefab_.get();
    const auto flash = [&](::game::ExternalReference_1<::game::MuzzleVFXProfile*>& reference) {
        ::game::MuzzleVFXProfile* profile = nullptr;
        if (reference.TryGetAsset(profile) && il2::alive(profile)) keep(profile);
        else profile = nullptr;
        flashes_.emplace_back(profile);
    };
    if (auto* gun = il2::get_component<::game::FirearmBase>(prefab)) {
        ::game::AudioProfileGunShot* sound = nullptr;
        if (gun->audio_shot().TryGetAsset(sound) && il2::alive(sound)) {
            sound_ = il2::Handle<::game::AudioProfileGunShot>(sound);
            // Its own are only heard from my own hand, and a real gun asks for them by itself.
            const sound::Gun kind = kind_of_gun(item_);
            const ::game::EventReference* const own[] = {&sound->_shots(), &sound->_shotsSuppressed()};
            for (const bool suppressed : {false, true}) {
                guessed_[suppressed] = !sound::is_known(event_of(*own[suppressed]));
                shots_of_others_[suppressed] = of_others(*own[suppressed], sound::shot_for_others(kind, suppressed));
                sound->LoadSampleData(shots_of_others_[suppressed]);
            }
        }
        if (auto* barrels = gun->GetBarrels())
            for (::game::Barrel* b : *barrels) {
                if (b) flash(b->muzzleVFX());
                else flashes_.emplace_back();
            }
    } else if (auto* enemys_gun = il2::get_component<::game::SosigGun>(prefab)) {
        flash(enemys_gun->muzzleFlash());
    } else if (auto* device = il2::get_component_in_children<::game::MuzzleDevice>(prefab, true)) {
        if (device->overrideMuzzleVFX()) flash(device->muzzleVFX());
        if (device->additionalSFXOnShot()) extra_sound_ = of_others(device->sfxOnShot());
    } else if (auto* toy = il2::get_component<::game::SimpleGun>(prefab)) {
        extra_sound_ = of_others(toy->shotShound());
    } else if (auto* capsule = il2::get_component<::game::PowerupCapsule>(prefab)) {
        ::game::VisualEffectDef* effect = nullptr;
        if (capsule->crushVfx().TryGetAsset(effect) && il2::alive(effect)) {
            effect->BeginLoadingPrefab();
            effect_ = il2::Handle<::game::VisualEffectDef>(effect);
        }
    }
}

::game::SosigGun* Kind::enemys() const { return prefab_.get() ? il2::get_component<::game::SosigGun>(prefab_.get()) : nullptr; }

::game::MuzzleVFXProfile* Kind::flash(int barrel) const {
    if (flashes_.empty()) return nullptr;
    return flashes_[size_t(std::clamp(barrel, 0, int(flashes_.size()) - 1))].live();
}

bool Kind::hitter(Stick& out) const {
    ::game::GameObject* prefab = prefab_.get();
    auto* h = prefab ? il2::get_component_in_children<::game::SosigMeleePlayerHitter>(prefab, true) : nullptr;
    if (!h) return false;
    // SosigMeleePlayerHitter.CheckForHit: a capsule along the z of its own object.
    const Pose here = inverse(il2::fast::pose(prefab->get_transform())) * il2::fast::pose(h->get_transform());
    const float half = h->height() * 0.5f;
    out = {here.point({0, 0, half}), here.point({0, 0, -half}), h->radius()};
    return true;
}

// ---- Gear

void Gear::appeared(Item item) {
    if (item == kNoItem) return;
    const auto [kind, fresh] = kinds_.try_emplace(item, item);
    kind->second.there++;
    kind->second.last_used = now_;
}

void Gear::went(Item item) {
    if (const auto kind = kinds_.find(item); kind != kinds_.end() && kind->second.there > 0) kind->second.there--;
}

Kind* Gear::of(Item item) {
    if (item == kNoItem) return nullptr;
    const auto [kind, fresh] = kinds_.try_emplace(item, item);
    kind->second.last_used = now_;
    return kind->second.ready() ? &kind->second : nullptr;
}

void Gear::update(double now) {
    now_ = now;
    if (now < next_look_) return;
    next_look_ = now + 0.05;
    // One at a time: when a world begins there are dozens. Whoever fires before is read by of().
    bool one = false;
    for (auto kind = kinds_.begin(); kind != kinds_.end();) {
        if (kind->second.there <= 0 && now - kind->second.last_used > kKept) {
            kind = kinds_.erase(kind);
            continue;
        }
        if (!one && !kind->second.has_been_read()) one = kind->second.ready();
        ++kind;
    }
}

void Gear::let_go() {
    for (auto& [item, kind] : kinds_) {
        kind.there = 0;
        kind.last_used = now_;
    }
}

void Gear::clear() { kinds_.clear(); }

// ---- definitions

::game::ProjectileDefinition* projectile_of(Item ammo, Kind* gun) {
    if (ammo != kNoItem) {
        auto* round = property<::game::ItemRoundDef>(content::item(ammo));
        return round ? round->get_ProjectileDef() : nullptr;
    }
    ::game::SosigGun* enemys = gun ? gun->enemys() : nullptr;
    ::game::ProjectileDefinition* projectile = nullptr;
    return enemys && enemys->ProjectileDef().TryGetAsset(projectile) ? projectile : nullptr;
}

float damage_to_players(::game::ItemDef* weapon) {
    auto* held_by_enemies = property<::game::ItemSosigHoldableDef>(weapon);
    return held_by_enemies && held_by_enemies->get_IsMelee() ? held_by_enemies->playerMeleeDamage() : 0;
}

namespace {

/// Of these the one that comes with the game and is the least `unlike`.
template <class P, class F>
Item most_like(::game::ReadOnlyCollection<P*>* from, F&& unlike) {
    auto* all = from ? il2::try_cast<il2::List<P*>>(reinterpret_cast<il2::Object*>(from->list().get())) : nullptr;
    Item best = kNoItem;
    int least = 0;
    for (int i = 0; all && i < all->size(); i++) {
        const Item number = (*all)[i] ? content::index_of((*all)[i]->Item_backing()) : kNoItem;
        if (number == kNoItem) continue;
        if (const int now = unlike((*all)[i].get()); best == kNoItem || now < least) best = number, least = now;
    }
    return best;
}

/// It is looked for once.
template <class F>
Item told(::game::ItemDef* definition, F&& instead) {
    const Item own = content::index_of(definition);
    if (own != kNoItem || !content::only_here(definition) || COOP_MUT("his_own_gun_is_silent")) return own;
    static auto& known = *new std::map<const ::game::ItemDef*, Item>;
    const auto [it, fresh] = known.try_emplace(definition, kNoItem);
    if (fresh) {
        it->second = instead();
        COOP_INFO("combat: for the others %s is %s", il2::name_of(definition).c_str(), std::string(content::ref_id(it->second)).c_str());
    }
    return it->second;
}

sound::Gun kind_of_gun(::game::ItemDef*);

}  // namespace

Item told_round(::game::ItemDef* round) {
    return told(round, [&] {
        const Item one = content::stand_in(round);
        return one != kNoItem ? one : content::index_of("extref://footlong.base/Round_45ACP_FMJ_M1911");
    });
}

Item told_gun(::game::ItemDef* gun, ::game::ItemDef* round) {
    return told(gun, [&] {
        auto* loaded = property<::game::ItemRoundDef>(round);
        ::game::RoundTypeDef* calibre = loaded ? loaded->get_ParentType() : nullptr;
        const Item one = il2::alive(calibre) ? most_like(::game::ItemDb::GetRoundTypeFirearms(calibre), [&](::game::ItemFirearmDef* other) { return int(kind_of_gun(other->Item_backing().get()) != kind_of_gun(gun)); }) : kNoItem;
        return one != kNoItem ? one : content::index_of("extref://footlong.base/M1911A1");
    });
}

Item told_weapon(::game::ItemDef* weapon) {
    return told(weapon, [&] {
        const Item one = content::stand_in(weapon);
        return one != kNoItem ? one : content::index_of("extref://footlong.base/KitchenKnife");
    });
}

Item told_toy(::game::ItemDef* toy) {
    return told(toy, [] { return content::index_of("extref://footlong.base/SimpleGun"); });
}

Item told_enemys_gun(::game::ItemDef* gun) {
    return told(gun, [&] {
        const Item one = content::stand_in(gun);
        return one != kNoItem ? one : content::index_of("extref://footlong.base/SosigGun_M9");
    });
}

Item told_grenade(::game::ItemDef* grenade, ::game::GameObject* bursts) {
    return told(grenade, [&] {
        const auto has = [&](auto* kind) { return il2::alive(bursts) && il2::get_component_in_children<std::remove_pointer_t<decltype(kind)>>(bursts, true) != nullptr; };
        const char* like = has((::game::StunExplosion*)nullptr) ? "Grenade_M84Stun" : has((::game::ChaffExplosion*)nullptr) ? "Grenade_TechChaff" : has((::game::CleanseExplosion*)nullptr) ? "Grenade_TechCleanse"
                         : has((::game::CryoExplosion*)nullptr) ? "Grenade_TechCryo" : has((::game::GravSinkExplosion*)nullptr) ? "Grenade_TechGravSink" : has((::game::VoltExplosion*)nullptr) ? "Grenade_TechVolt"
                                                                                                                                                                                               : "Grenade_M67";
        return content::index_of(std::string("extref://footlong.base/") + like);
    });
}

sound::Gun kind_of_gun(Item item) { return kind_of_gun(item != kNoItem ? content::item(item) : nullptr); }

namespace {

sound::Gun kind_of_gun(::game::ItemDef* definition) {
    using Type = ::game::TagFirearmType;
    auto* firearm = property<::game::ItemFirearmDef>(definition);
    il2::Array<Type>* types = firearm ? firearm->_type().get() : nullptr;
    const auto is = [&](Type type) { return types && std::find(types->begin(), types->end(), type) != types->end(); };
    if (is(Type::Shotgun)) return sound::Gun::Shotgun;
    // Long guns that fire what pistols fire.
    const bool small = is(Type::SubmachineGun) || is(Type::PistolCaliberCarbine) || is(Type::PersonalDefenseWeapon) || is(Type::Plinker);
    return is(Type::LongGun) && !small ? sound::Gun::Rifle : sound::Gun::Pistol;
}

}  // namespace

}  // namespace coop::combat::glue
