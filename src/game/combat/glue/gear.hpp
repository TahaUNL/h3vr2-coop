// What weapons are made of, as far as showing a shot, a blow or an explosion needs it: read from the definitions and
// prefabs of the game, because a gun in the hands of somebody else is a picture here, without any of its classes.
#pragma once

#include <array>
#include <map>
#include <string>
#include <vector>

#include "game/combat/messages.hpp"
#include "game/combat/touch.hpp"
#include "game/content.hpp"
#include "game/sound/sound.hpp"
#include "gen/FMODUnity/EventReference.layout.hpp"
#include "il2/runtime.hpp"

namespace game {
struct AudioProfileGunShot;
struct GameObject;
struct MuzzleVFXProfile;
struct PowerupCapsule;
struct ProjectileDefinition;
struct SosigGun;
struct SosigHoldable;
struct VisualEffectDef;
}  // namespace game

namespace game {
struct ItemDef;
}  // namespace game

namespace coop::combat::glue {

/// Of one kind of item. Everything that points into the prefab is asked from it anew: it lives as long as this.
class Kind {
public:
    explicit Kind(Item);
    ~Kind();
    Kind(const Kind&) = delete;
    Kind& operator=(const Kind&) = delete;

    /// Its prefab is in memory, and its sounds and flashes are on their way there. The first time is some work: it looks
    /// into the prefab and asks for them.
    bool ready();
    bool has_been_read() const { return read_; }
    bool failed() const { return prefab_.failed(); }
    ::game::GameObject* prefab() const { return prefab_.get(); }

    // ---- guns
    /// What it sounds like for whoever fires it himself. Null: an enemy's gun, the toy gun, not a gun.
    ::game::AudioProfileGunShot* sound() const;
    /// What it sounds like in the hands of another player, without a silencer and with one. None: nobody else hears it.
    const ::game::EventReference& shot_of_others(bool suppressed) const { return shots_of_others_[suppressed]; }
    /// The mod does not know its own sound: that of others is chosen by what kind of gun it is.
    bool is_a_guess(bool suppressed) const { return guessed_[suppressed]; }
    /// Null: a player's gun.
    ::game::SosigGun* enemys() const;
    /// The flash of this barrel; of a muzzle device: the one that takes the place of the gun's. Null: none.
    ::game::MuzzleVFXProfile* flash(int barrel) const;
    /// Sound of a muzzle device, and of the toy gun, in the hands of another player. Its GUID is zero: none.
    const ::game::EventReference& extra_sound() const { return extra_sound_; }

    // ---- blades and clubs of enemies
    /// What hurts a player, in the space of the item. False: nothing.
    bool hitter(Stick& out) const;

    // ---- a capsule
    ::game::VisualEffectDef* crush_effect() const;

    int there = 0;         // things of this kind in the world
    double last_used = 0;

private:
    void read();

    const Item item_;
    content::Prefab prefab_;
    bool read_ = false;
    il2::Handle<::game::AudioProfileGunShot> sound_;
    std::array<::game::EventReference, 2> shots_of_others_{};
    std::array<bool, 2> guessed_{};
    std::vector<il2::Handle<::game::MuzzleVFXProfile>> flashes_;
    il2::Handle<::game::VisualEffectDef> effect_;
    ::game::EventReference extra_sound_{};
};

class Gear {
public:
    /// Things of this kind are in the world now, or no more. Guns, grenades and capsules are made ready at once: the first
    /// shot would have no sound otherwise.
    void appeared(Item);
    void went(Item);
    /// Null: not ready yet; it is loaded from now on. Kept for half a minute after the last use.
    Kind* of(Item);
    void update(double now);
    /// The world has no things any more. What was used lately may still be seen (an explosion), so it goes by and by.
    void let_go();
    /// Everything is given back to the game at once.
    void clear();
    size_t size() const { return kinds_.size(); }

private:
    std::map<Item, Kind> kinds_;
    double now_ = 0, next_look_ = 0;
};

/// What this round, or if there is none this gun of an enemy, throws. Null: unknown.
::game::ProjectileDefinition* projectile_of(Item ammo, Kind* gun);

/// What an enemy does to a player with this. 0: he has no number for it.
float damage_to_players(::game::ItemDef* weapon);

/// What it is for the ear, by what the game calls it.
sound::Gun kind_of_gun(Item);

/// What the others are told of a shot and of a stroke. What my player has out of a pack that they need not have (content::only_here) has no number, and without one a shot would have no sound and no bullet, and a club would
/// be a fist. So they hear of what the game itself has for the same calibre and is most like it; of anything else if there is nothing.
Item told_round(::game::ItemDef*);
Item told_gun(::game::ItemDef* gun, ::game::ItemDef* round);
Item told_weapon(::game::ItemDef*);
/// The gun without rounds that stands about in the hub, and that of an enemy.
Item told_toy(::game::ItemDef*);
Item told_enemys_gun(::game::ItemDef*);
/// `bursts`: what the grenade leaves where it explodes. The others are told one that does the same.
Item told_grenade(::game::ItemDef*, ::game::GameObject* bursts);

/// No sound.
bool is_none(const ::game::EventReference&);
/// The same sound in the words of the sound feature, and in those of the game.
sound::Event event_of(const ::game::EventReference&);
::game::EventReference reference_to(const sound::Event&);

}  // namespace coop::combat::glue
