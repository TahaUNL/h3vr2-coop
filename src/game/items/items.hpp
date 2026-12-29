// Every gun, magazine, round and tool is one thing for all players (docs/ITEMS.md). This is all that the other
// features see of it.
//
// An item is named by its entity, and it has one as long as it is out in the open: held, in a holster, with an
// enemy, or lying around. What is worn, in a bag, in the stash or on a shop's shelf is private and has none.
// Everything here works without a session too: nothing has an entity then, and everything is mine.
#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <span>

#include "base/math.hpp"
#include "game/content.hpp"
#include "game/local_player.hpp"
#include "rep/types.hpp"

namespace game {
struct Component;
struct GameObject;
struct Material;
struct Rigidbody;
struct Throwable;
struct Transform;
}  // namespace game

namespace coop::ghost {
class Ghost;
}
namespace coop::mod {
class Module;
}

namespace coop::items {

using local::Hand;
using local::kLeft;
using local::kRight;

// ---- which item, and whose. The object can be any part of it: a slide, a grip, a collider. A magazine in a
// gun is an item of its own.

rep::EntityId entity_of(::game::GameObject*);
rep::EntityId entity_of(::game::Component*);

/// An item or a part of one, also when it is private or has no entity yet.
bool is_item(::game::GameObject*);

/// May it act on this machine: shoot, burn down, hurt, be counted? False only for what another machine
/// decides about, and for what the mod takes out of the world in this frame. True for everything that is not an item in
/// the open, and for everything while this feature is off.
bool mine(::game::GameObject*);
bool mine(::game::Component*);

/// Mine, and nobody can get it any more: it may be used up now, put into something or joined with something.
/// If this is false the call has asked for it, provided that it can be had at all (nobody else holds it): ask
/// again in the next frames, an answer takes a round trip. Whatever cannot be undone waits for this.
/// Things that somebody else has thrown somewhere become mine by this call: ask mine() first where that is not
/// what is meant (a coin slot).
bool secure(::game::GameObject*);

/// secure() for several things, all or none, and a call when it is decided, perhaps from inside this one. Null
/// and private things count as mine. `ours` = false: somebody else has one of them, or the session has ended
/// in between; nothing was taken.
void take_first(std::span<::game::GameObject* const> objects, std::function<void(bool ours)> then);

/// Something of my player pushes or hits it: a hand, a bullet, a thing that flies. From now on it moves on this
/// machine, so its body can take the push in this very moment. False: it cannot be moved from here.
bool wake(::game::GameObject*);

/// Whose explosion it is when this grenade goes off: his who had it in his hand last when it began to burn. It stays his when somebody else strikes it
/// away then, or picks it up and throws it on, and also when he has left. My own player's as long as nobody else is known to have thrown it.
rep::PeerId thrown_by(::game::GameObject* grenade);

/// In whose hand it has been last. Who has only struck it away has not had it there. It is known for a moment longer than the thing exists. kNoPeer: in nobody's since this machine knows it.
rep::PeerId last_in_hand(rep::EntityId);

// ---- where it is

struct Standing {
    enum class As : u8 {
        Nothing,  // there is no real object here, at most a ghost
        Live,     // mine: the game and the player do with it what they want
        OnRails,  // solid, but moved by the mod only
        Parked,   // inactive, because somebody else holds it
    };
    As as = As::Nothing;
    ::game::GameObject* object = nullptr;  // the root object of this one item, also when it is part of a gun
};
Standing object_of(rep::EntityId);

/// Its picture, while it is shown by one. Null: the real object is shown, or nothing.
ghost::Ghost* ghost_of(rep::EntityId);

/// What a hand of my player has in it, for bodies: the others see the wrist relative to it. Valid from this
/// feature's late() on.
struct InHand {
    rep::EntityId item = rep::kNoEntity;  // the gun when the hand is at its magazine or its slide. kNoEntity: nothing that has one
    Pose pose;                            // of the item in the world, the same that the others get for this moment
};
InHand in_hand(Hand);

/// In a hand, a holster, on the shoulder or in a bag of my player.
bool carried_by_me(::game::GameObject*);
/// Another player has it in his hand: where one sees it there. What stands here for it does not say so. It is switched off and lies where he took it up, or it is
/// awake beside an enemy because he can strike with it (lead()).
std::optional<Pose> in_a_friends_hand(::game::GameObject*);

// ---- what is to be seen on a player, for his image in the mirror

/// Everything that is drawn below this object, seen with its root at `at` (world) and `scale` times as large as it is now. The root itself can be
/// switched off: the game does that with what is stored.
struct Seen {
    ::game::GameObject* object = nullptr;
    Pose at;
    float scale = 1;
    bool moves = true;  // false: it hangs there, and nothing in it moves
    u32 made_of = 0;    // another number: something has been joined to it, or has come off
    ::game::Material* paint = nullptr;  // instead of its own
};
/// What he has in his hands, in his holsters and on his shoulder, and the circles of all his pockets, also of empty ones: of a friend as he is
/// shown here in this frame, of my own player with or without a session, and what hangs on him where his image has it. To be asked in late(),
/// after the items and the bodies.
void each_seen_on(rep::PeerId who, const std::function<void(const Seen&)>& f);

/// The mod has just made it, brought it back or put it there (0.3 s): what it does now is not the deed of anybody.
/// For sounds of impacts, for targets that count what touches them. Not for one that lay here for others and is in my
/// player's hand now: that is his deed.
bool settling(::game::GameObject*);

// ---- things that other features do with items

/// Death: my hands open and what they held falls. Holsters keep their content.
void drop_everything();
/// The same for one hand, when somebody else than he opens it: what is in it falls and is not thrown. False: this feature is off, and nothing was done.
bool open_hand(Hand);

/// My player is out until the next level: every security card that he has on him falls down where he is, for the others need them for doors and exits. Out of his
/// hands, holsters and pockets, his bags and the bags in them, and with what he has locked to himself. All else stays on him.
void leave_cards();

/// Before my player leaves the session: call it in every frame until it is true (a round trip or two, three seconds
/// at most), then flush once more and say goodbye. What he has in his hands and holsters stays with the others; in the
/// hub it leaves with him.
bool part_with_everything();

/// Its end is on the way, but its picture is needed for a moment longer: when the entity ends after this call,
/// what is seen of it stays where it is until used_up(), or for two seconds at most. object_of() and ghost_of() answer
/// for it as long. A grenade ends before its explosion is to be seen.
void keep_shown(rep::EntityId);

/// An explosion was shown here and has used up the object of this item. No new one is made; the end of the entity
/// is on its way, or has been.
void used_up(rep::EntityId);

// ---- with enemies, on the host. What an enemy has is seen by everybody and can be taken from him.

/// Call it when it changes; a thing that ends or that my player takes is forgotten by itself. What a guest has left
/// lying there becomes the host's by this. False: he cannot have it, somebody else has just taken it, so he lets go.
/// Better is to ask secure() before he picks something up.
bool held_by_enemy(::game::GameObject*, rep::EntityId enemy, int hand);
/// `pose`: relative to the link.
bool on_enemy(::game::GameObject*, rep::EntityId enemy, int link, const Pose& pose);
/// He has dropped it, or it has fallen off him.
void let_go(::game::GameObject*);

/// Host: puts something of the host's (or of nobody) into a player's hand: he has asked for it and his hand is
/// closed around it, or around a Handle. If it is not any more, the thing falls down there. Also for something that was
/// made in this very frame: it goes as soon as it is an item, within a second, or stays where it is. False: he is not
/// here, or it is not the host's to give.
bool give(::game::GameObject*, rep::PeerId to, Hand hand);

/// Something invisible of the size of an item that my player can grip where there is no item, only a picture: clothes on
/// an enemy. It hangs on a transform and moves with it, and is gone with either of the two. Whoever has made it asks the
/// host for the real thing when a hand is closed around it; what comes with give() then goes into that hand by itself.
class Handle {
public:
    Handle();
    Handle(content::Index item, ::game::Transform* on);
    ~Handle();
    Handle(Handle&&) noexcept;
    Handle& operator=(Handle&&) noexcept;

    /// The hand of my player that is closed around it.
    std::optional<Hand> held_by() const;
    /// He does not get anything: his hand opens.
    void open_hand();
    /// The picture of the thing: the game measures from a hand to the points where one grips that, as with the thing itself, and no longer
    /// to its middle. So a pack does not hide the back that it hangs on.
    void grip_at(::game::GameObject* piece);

private:
    struct Body;
    std::unique_ptr<Body> body_;
};

// ---- things that every machine has already

/// Fuses, coils, chips: this object stands for the item with this key on every machine. Both roles call it, after the
/// level is built and before the world opens. The item is then bound to the object that is there instead of being
/// made anew. Another key for the same object replaces the first one, also later.
void keyed(::game::GameObject*, u64 key);
/// The real object for it, wherever it is now. Null: gone, or only a picture here.
::game::GameObject* find_keyed(u64 key);
rep::EntityId entity_with_key(u64 key);

/// The mod has put this into the scene here, as the game has done it at the host's: a crate. It is no item, and what is loose in it is moved by nobody who walks through it, like
/// all that a level has put there loose.
void put_there(::game::GameObject* root);

/// Host: everything that lay in the scene has its entity. The world can be opened for the others.
bool announced();

// ---- the hand of a guest in the host's game (game/led, docs/COMBAT.md 14)

/// What the physics moves of an item: the body of its whole group. All of it is null when it does not stand here.
struct Moving {
    ::game::Throwable* throwable = nullptr;
    ::game::Rigidbody* body = nullptr;
    ::game::Transform* top = nullptr;   // of that body
    ::game::Transform* item = nullptr;  // of the item itself
    explicit operator bool() const { return throwable && body && top && item; }
};
Moving moving(rep::EntityId);

/// Host: what stands here for a thing that a guest has is awake in the physics from now on, solid and unseen, and whoever calls this moves it. Every frame again. False: there is
/// nothing here that is made of the same things, or it is not ready yet. `in`: he says that its blade is in somebody; then it is in him here as well, if he has told in whom.
bool lead(rep::EntityId, bool in = false);
/// It is over: on rails, or away while his picture has it in the hand. `drawn`: its blade is pulled out of whom it is in.
void lead_no_more(rep::EntityId, bool drawn = false);
/// It is seen, and the picture in his hand is not.
void show_led(rep::EntityId, bool);
/// His hand pulls at it, or does not: then it has weight. `times` heavier than in the hand of the host's own player.
void pulled(rep::EntityId, bool, float times = 1);
/// The item that leads the group of this one: the gun of a magazine. Itself when it is joined to nothing.
rep::EntityId whole_of(rep::EntityId);
struct Led {
    rep::EntityId item = rep::kNoEntity;
    rep::PeerId owner = rep::kNoPeer;
    bool in_a_hand = false;  // of its owner
};
/// All that are led now. Also what nobody has asked for: a thing of the host's that sticks in an enemy when a guest gets it goes on sticking in him.
void each_led(const std::function<void(const Led&)>&);

/// f(where, m/s) for all that others have and that is quick here in this frame: thrown, or swung.
void each_quick(const std::function<void(Vec3 at, Vec3 velocity)>&);

/// In whom a blade of its group is, on this machine and now: an enemy or a player. kNoEntity: nobody. `blade`: the item that has it, a bayonet on this gun.
rep::EntityId stuck_in(rep::EntityId, int* link = nullptr, rep::EntityId* blade = nullptr);
/// In whom it is for whoever has it, as he has said it last (item_state::kCut). Here it can be otherwise for a moment.
rep::EntityId said_in(rep::EntityId);
/// It is not in there any more, and nobody is told.
void take_out(rep::EntityId);

// ---- where things come from

enum class Origin : u8 {
    Play,     // the player or the game made it in the course of play. Shared as soon as it is in the open
    World,    // belongs to the scene: loot, the default things of a sandbox. The host's counts, a client's is removed
    OnShow,   // of a quest, a preview on a panel, a reward behind glass: becomes an item when my player takes it
    Private,  // of a shop: nobody else's business until release(), also in my player's hand
    Nothing,  // never an item for anybody: what the mod makes for itself, what the game makes to warm itself up
};

/// Everything that the game creates while this lives has this origin. Scopes nest, the inner one counts.
class MadeBy {
public:
    explicit MadeBy(Origin origin) : before_(current_) { current_ = origin; }
    ~MadeBy() { current_ = before_; }
    MadeBy(const MadeBy&) = delete;
    MadeBy& operator=(const MadeBy&) = delete;

    static Origin current() { return current_; }

private:
    inline static Origin current_ = Origin::Play;
    Origin before_;
};

// ---- the goods of the hub's stores, for the feature of the stores (game/stores). A box that nobody has paid for is a thing like any other, but that it belongs to its store

/// Of a store that sells to everybody, and which does not do so here: nothing of it is seen, gripped or heard on this machine. Where a friend's hand is who holds it can be asked all the
/// same. Also what a friend has paid for there and has left on its shelf until now.
bool unseen(rep::EntityId);
/// f(store, object or null, entity or kNoEntity) for every box that a store sells and nobody has paid for, whoever has it, told already or not; without an object when there is none
/// here. Not for one that is on its way out. Also without a session.
void each_for_sale(const std::function<void(int store, ::game::GameObject*, rep::EntityId)>& f);
/// Another number when one of those with an entity has come or gone, or is another object here.
u64 for_sale_version();

/// A thing belongs to my player from now on: he has paid for a private one, or he has brought this one along and the scene that is just
/// being built opens his hand.
void release(::game::GameObject*);

std::unique_ptr<mod::Module> make_module();

}  // namespace coop::items
