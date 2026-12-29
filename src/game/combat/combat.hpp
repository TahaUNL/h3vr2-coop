// Shots, hits, blasts and damage between players, enemies and things. Who decides what: docs/COMBAT.md.
// This is all that the other features see of it.
#pragma once

#include <memory>
#include <string_view>

#include "base/math.hpp"
#include "rep/types.hpp"

namespace game {
struct Collider;
struct Component;
struct DamageSource;
struct UnityObject;
}  // namespace game

namespace coop::mod {
class Module;
}

namespace coop::combat {

std::unique_ptr<mod::Module> make_module();

/// Whose projectile it is. Every machine asks this about every hit before the game may act on it.
enum class Tag : u8 {
    Own,     // my player fired it: this machine finds its hits, on enemies, things and other players
    Shared,  // of an enemy, a turret, an explosion: it flies on every machine, and each lets it hit only what
             // that machine decides about
    Ghost,   // another player fired it: a picture that leaves traces on walls and nothing else
};

/// Projectiles made while it lives have this tag; without one they are my player's. Scopes nest.
class Scope {
public:
    explicit Scope(Tag tag) : before_(current_) { current_ = tag; }
    ~Scope() { current_ = before_; }
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;

    static Tag current() { return current_; }

private:
    friend class Core;
    inline static Tag current_ = Tag::Own;
    Tag before_;
};

/// Who did it, for damage that is applied or shown on this machine: his AI entity here and his name. Entities
/// differ between machines, so a source is made here and never sent.
::game::DamageSource attacker(rep::PeerId, std::string_view weapon = {});

struct Shot;   // messages.hpp
struct Blast;

/// The player who is behind this damage, my own too. kNoPeer: an enemy, nobody.
rep::PeerId who_did(const ::game::DamageSource&);
/// Host: whose deed it is what the game does in this moment, where this feature knows it better than the source that is written there. Of what explodes, pulls and flies about after it: his in
/// whose hand it has been last, a grenade of an enemy's launcher too, or who has shot the drone; also when he has left meanwhile. (Whose explosion it is for friendly fire is something else: his who
/// has thrown it first.) Or he has told the stroke that the host repeats. My own player too. kNoPeer: it does not know better.
rep::PeerId whose_deed();
/// The source of what somebody else does with his bare hand. In the numbers of the game nobody stands behind a fist, and an enemy does not know who has struck him; so it is here. Only
/// who_did() finds him: his number is in the words, which nobody reads of a source without an entity, and goes wherever the game takes them. It lets an enemy who bleeds to death die of
/// what has struck him last (SosigBody.lastBleedHit).
::game::DamageSource bare_hand(rep::PeerId);

/// Shows a shot of something that has no entity of its own. `muzzle`: where it leaves from; null: from the
/// place in the shot. Guns that are items need no call: players' and enemies' shots are recorded and shown by
/// this feature.
void show_shot(const Shot&, const Pose* muzzle, Tag);

/// An explosion that was decided elsewhere. Every machine runs the whole of it: it hurts this machine's player
/// and, on the host, enemies and things.
void show_blast(const Blast&);

/// A weapon of an enemy, a line with a radius, strikes here by the game's own code, which asks for the boxes of its player. True: his body
/// can be struck too, and `box` is what the game is to take for what it touches; null: nothing. If the game makes a blow of it at once, that
/// gets the right place. False: the game's answer counts.
bool touches_me(Vec3 a, Vec3 b, float radius, ::game::Collider*& box);

/// An enemy or a drone has died on this machine's picture of it, for whatever reason. If my player killed it, the
/// game's Kill event is raised with him as the source, so that score, statistics and quests count it: once per
/// enemy, however often this is called. On clients only; on the host the game does it itself.
/// `body`: the SosigBody or Weenie here. `definition`: its SosigProfile or ItemWeenieDef.
void credit_kill(rep::EntityId enemy, rep::PeerId killer, ::game::Component* body, ::game::UnityObject* definition);

// What the bodies can rely on: a bullet reaches the links of a puppet only when my player fired it. So whatever
// SosigLink.TakeHitDamage, BluntHit, StartCut, UpdateCut and EndCut do to a puppet is my player's deed and is
// recorded; everything else that touches it (explosions, their after-effects) is swallowed.

}  // namespace coop::combat
