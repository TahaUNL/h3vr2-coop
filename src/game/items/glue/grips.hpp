// My player's hands and the places in which the game keeps things: who has what, and how it is taken out of there without
// leaving anything behind. For rails.* and holding.*.
#pragma once

#include "game/items/glue/anatomy.hpp"
#include "game/local_player.hpp"

namespace game {
struct InteractionHand;
struct Interactable;
struct IStorage;
struct Pocket;
}  // namespace game

namespace coop::items {

/// What is in this hand and is still there. Null: nothing. It can be the game's object above several joined things.
::game::Interactable* in(::game::InteractionHand*);

/// The hand is somewhere on this assembly, also at a slide, a handle or an open barrel.
bool has(::game::InteractionHand*, const Assembly&, const Things&);

/// Opens it. Also when the game fails in the middle of that, it is empty afterwards and can take something new.
void open(::game::InteractionHand*);

/// Opens every hand that is on it. A sight in the hand does not snap onto the rail that it is just held over.
void out_of_hands(const Assembly&, const Things&);

/// One of several rounds in one hand: the others stay in it. False: it is none of several, or of a stack that is stored.
bool out_of_handful(Anatomies&, const Body&);

/// The one of its storables that a pocket or a bag has, and that is not always its own: a gun with a sight is stored as what the
/// game has made of both.
::game::Storable* storable_of(const Assembly&);
/// Null: in none, or in one that is gone.
::game::IStorage* storage_of(const Assembly&);
/// The pocket or the grid that it is in is gone. When the game destroys a container, a bag, or a bag on a page of the stash, it
/// leaves behind what was in there: switched off, where it was, still said to be in it, for as long as the scene stands. That
/// storage must not be asked anything.
bool left_behind(const ::game::Storable*);

/// Where the picture of something hangs that is in a pocket, as the pose of the object that would be there. `parent`: the pocket
/// that shows it; for a belt that my player wears that is one on the worn copy of the belt. False: nobody sees it.
bool seen_in_pocket(::game::Pocket* shows, ::game::Storable* stored, Pose& out, float& scale);
/// The pocket on the worn copy that shows what is in this one, or the same. `which`: its number on that copy.
::game::Pocket* shown_by(Things&, Anatomies&, ::game::Pocket*, u8* which = nullptr);

/// Which of the slots for clothes has this, local::Worn. -1: it is not on my player.
int worn_in(::game::IStorage*);
/// The slot of what my player wears that this real pocket belongs to, or kShoulder. -1: he does not have it on.
int worn_slot(::game::Pocket*);
/// Null while he is not there.
::game::Pocket* sling();

/// The pocket to which this is locked, never the copy that the wearer of a belt sees. Null: it is locked to none. `plugged`: it is out in the open, and the game has switched off the storable
/// that would bring it back there: it does so with a chip in a socket.
::game::Pocket* locked_to(const Assembly&, bool* plugged = nullptr);
/// The holster that it came from pulls it back by itself, as long as it is tied to it.
void untie(const Assembly&);
/// Out of the pocket, the bag or the slot for clothes; the harness is untied. Afterwards it stands where it was seen, active.
/// False: the game does not give it out.
bool out_of_storage(Things&, Anatomies&, const Assembly&);

}  // namespace coop::items
