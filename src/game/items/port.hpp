// What the core of the items needs from the game. The glue answers with the game's classes, the tests with a
// made-up world. Nothing here decides anything, and nothing throws: what goes wrong in the game is booked by the
// glue and comes back as the answer that is meant for it.
//
// The core reads at the end of a frame, when the game's chains of calls are over, and acts at its start or at its
// end. Only secure() and wake() of items.hpp come from inside hooks; they need take_away() and make_live().
#pragma once

#include <memory>
#include <span>
#include <vector>

#include "base/math.hpp"
#include "game/items/fields.hpp"
#include "game/items/hanging.hpp"
#include "game/items/items.hpp"

namespace coop::items {

/// A real object of the game that is one item. A number that is valid as long as the scene stands and never used
/// twice; 0: none. What the game has joined (a gun, its magazine, its sights) is a group. Where a comment says
/// "its group", any thing of the group can be given.
using Thing = u32;

/// A thing that has not been there before.
struct Born {
    Thing thing = 0;
    u16 def = 0xFFFF;
    Origin origin = Origin::Play;
    u64 key = 0;     // every machine has this one: keyed(), or it was placed in the scene
    Thing from = 0;  // the gun or the box it came out of, if that is known
};

/// Where a group is.
struct Spot {
    enum class In : u8 {
        Gone,     // destroyed
        Nothing,  // it has turned out to be no item: a spent case; or nobody can reach it any more: the bag that it was in is gone
        Open,     // in the world, or in a hand
        Slot,     // in a holster or on the shoulder of my player
        Private,  // worn, in a bag, in the stash, on a shelf, in a machine
    };
    In in = In::Gone;
    Thing inside = 0;     // Private: the item whose bag or pocket it is in; 0: not in an item
    bool on_me = false;   // Private: my player wears it, or it is in something that he wears
    u8 slot = 0;          // Slot: local::Worn or kShoulder; the pose is relative to local::slot_pose()
    u8 pocket = 0;        // Slot: which one of that belt or vest
    Pose pose;
    float scale = 1;
    bool copies = false;  // Slot: spawn-locked
    /// My player has locked its group to this holster of what he wears, wherever it is now: the game brings it back there by itself as soon as he does not hold it.
    bool tied = false;
    u8 tied_slot = 0, tied_pocket = 0;
    /// Open, and tied: it sits in a socket, and for so long the game does not bring it back.
    bool plugged = false;
    /// A store of the hub sells it, and nobody has paid for it yet, wherever it is. Own: a store of my player alone. Common: one that sells to everybody.
    enum class Goods : u8 { None, Own, Common } goods = Goods::None;
    u8 store = 0;  // and which
};

/// A group written down.
struct Saved {
    /// Nothing worth telling has changed since the content that was given.
    bool same = false;
    u64 identity = 0;
    /// The group in the order in which building it brings the things out. Can be less than the group when the game
    /// cannot write down all of it.
    std::vector<Thing> things;
    std::vector<u8> payload;
};

struct BuildOrder {
    u16 def = 0xFFFF;
    /// Empty: a fresh one from its definition.
    Bytes payload;
    /// From the definition only: the rest of the payload has failed before.
    bool plain = false;
    /// Which thing of the payload has the definition, and is wanted when it is plain.
    int leads = 0;
    /// A thing of its own that only begins as the other one is.
    bool copy = false;
    /// There is no later frame: what has to be loaded for it is loaded now, also if the game stands still for that.
    bool at_once = false;
    Pose pose;
};

/// Working: nothing more in this frame. More: a piece is done, and there is another one.
enum class Progress : u8 { Working, More, Done, Failed };

/// Has just stopped being seen here, or goes out of my player's hand.
struct Went {
    u16 def = 0xFFFF;
    Pose at;
};

/// What the one who has a bag in his hands has done with it. `open`: also while it unfolds, and not any more while it folds up.
struct Opened {
    bool open = false, fixed = false;
    friend bool operator==(const Opened&, const Opened&) = default;
};

/// How a bag that stands here is changed.
struct Changes {
    const BuildOrder& order;
    /// These have come out of it here, and that is not settled yet: nothing is made in their place.
    std::span<const Thing> out;
    /// These have been put into it here, and its owner has not said yet that they are in there: they stay.
    std::span<const Thing> in;
    /// Things of these definitions will be seen in the next moment, but are not yet: what goes out of the bag waits for them, so that it is never nowhere.
    std::span<const u16> coming;
    /// What is new in there glides into its place from where one of its kind has just been.
    std::span<const Went> went;
    /// Whether it is open says who holds it, and not its content, which can be some seconds old. AsItIs: my player sees it in his hand, and show_open() takes care of that.
    enum class Open : u8 { ByContent, Yes, No, AsItIs } open = Open::ByContent;
};

/// Of an item that somebody else holds: ghost::Ghost.
class Picture {
public:
    virtual ~Picture() = default;
    /// For the time until everything is there that the owner has written. Again when the picture is used again.
    virtual void fill_from(Thing) = 0;
    /// Reads all fields of its entity.
    virtual void read() = 0;
    virtual void streamed(rep::FieldId) = 0;
    virtual void state_changed(rep::FieldId) = 0;
    virtual bool complete() const = 0;
    virtual bool failed() const = 0;
    /// Moves its parts to where they were at this moment of the owner.
    virtual void update(PeerId owner) = 0;
    virtual void place(const Pose&, float scale) = 0;
    virtual void show(bool) = 0;
};

/// Of an item that my player holds, for the pictures of the others: ghost::LookWriter.
class Look {
public:
    virtual ~Look() = default;
    /// On every network tick. The item itself, not its group.
    virtual void write(Thing) = 0;
    /// It stays mine but goes out of my hands.
    virtual void stop() = 0;
    virtual void restart() = 0;
};

class Port {
public:
    virtual ~Port() = default;

    // ---- what the game has, now

    /// Things that have come into being since the last call, also those that are stored inside of what build() makes;
    /// what build() itself hands out is left out. In the frame of its birth a thing is not finished: a gun has no
    /// magazine yet, a case does not know that it is spent.
    virtual void births(std::vector<Born>& out) = 0;
    /// One thing of each group that this hand holds: a gun is one group, also when the hand is at its slide; five
    /// rounds in one hand are five.
    virtual void held(Hand, std::vector<Thing>& out) = 0;
    /// The item whose handle this hand holds.
    virtual EntityId handle_in(Hand) = 0;
    /// The hand has no item, but the player keeps it closed: around nothing, or around a Handle of another feature. Never while he is dead.
    virtual bool grasping(Hand) = 0;
    /// One thing of each group in the holsters and on the shoulder of my player.
    virtual void in_slots(std::vector<Thing>& out) = 0;

    /// Its group.
    virtual Spot where(Thing) = 0;
    /// The whole group, first the thing that the game lets lead it: for equal parts that can be another one on another
    /// machine. Alone in it when it is not joined to anything; empty when it is gone.
    virtual void group(Thing, std::vector<Thing>& out) = 0;
    /// Everything that is stored in its group, and in that. Cheap for what has no room for anything.
    virtual void stored_in(Thing, std::vector<Thing>& out) = 0;
    /// This one thing, whatever is in it, is one that the game never lets be lost: the way out of a level hangs on it.
    virtual bool irreplaceable(Thing) = 0;
    /// There is or was something here that the games of the others need not know (content::more_than_the_game). False for nearly everybody, and then only_here() is never asked.
    virtual bool more_here() = 0;
    /// This one thing is out of a pack that not everybody has, or has something of that in it, or is joined to a thing that leads its group and is one (but for a stack, in which each is what it is): no other machine could show or build it. save() leaves it out.
    virtual bool only_here(Thing) = 0;
    /// The same of this one thing itself, and not because it hangs on one that is. What only hangs on it can be somebody else's: my player has just clipped it to that.
    virtual bool strange(Thing) = 0;
    /// An enemy has it: from now on the others are told what the game itself has that is most like it (content::stand_in), and only_here() is not true of it any more. Returns the number of that; 0xFFFF: there is
    /// nothing like it. `on` false: it is again what it is.
    virtual u16 tell_as_another(Thing, bool on) = 0;
    /// A security card: doors and exits open to it (SecCard).
    virtual bool card(Thing) = 0;
    /// Its owner has opened this bag and fixed it in the air. It hangs there whoever it belongs to for the moment.
    virtual bool hangs(Thing) = 0;
    /// Of a bag of my player's. False: it is none.
    virtual bool opened(Thing, Opened& out) = 0;
    /// Of this one thing, in the world.
    virtual Pose pose(Thing) = 0;
    /// The game has put its group somewhere else in one go since the last call: my player has turned in a step, or has
    /// teleported with it in his hand.
    virtual bool jumped(Thing) = 0;
    /// Its group is there and does not move, the game does not simulate it for the moment, and nothing on it may still swing to where the others do not
    /// have it. What is not asleep is looked at in every frame.
    virtual bool asleep(Thing) = 0;
    /// A blade of its group is in the body of an enemy or a player. True with nobody as the body: it is in somebody whom only this machine has, and in nobody else.
    struct Cut {
        EntityId body = rep::kNoEntity;
        u8 link = 0;
        Thing with = 0;  // the thing of the group whose blade it is, and which one of its blades
        u8 blade = 0;
        bool slash = false;
        Thing in = 0;  // it is in nobody, but in this thing: a chunk of meat, a pack, a cap
    };
    /// False: in nobody. Then `out.in` can say in which thing it is.
    virtual bool stuck_in(Thing, Cut& out) = 0;
    /// A number that changes when something about its group has changed that others would notice. Cheap.
    virtual u32 mark(Thing) = 0;
    /// Nothing in its group is on its way: no bolt, no hammer.
    virtual bool at_rest(Thing) = 0;
    /// Writes its group down. `before`: what the registry has for it, if anything. `alone`: only this one, out of a stack that lies in a bag and in which each is an item for itself.
    virtual void save(Thing, const Content* before, Saved& out, bool alone = false) = 0;

    // ---- making and ending

    /// Makes the things of a content, parked, in the order of the content. Called again with the same number, in
    /// later frames, until it is no longer Working. `job` is new for every order.
    virtual Progress build(u32 job, const BuildOrder&, std::vector<Thing>& out) = 0;
    virtual void cancel_build(u32 job) = 0;
    /// A bag, joined to nothing: what is in its pockets can be changed while it stands here.
    virtual bool is_bag(Thing) = 0;
    /// Such a bag, on rails or parked, becomes what the content says: only what has come or gone in it is made or destroyed, one thing with each call. What it takes out counts
    /// as gone. Failed: that cannot be done with this one, and it has to be made anew.
    virtual Progress follow(u32 job, Thing bag, const Changes&) = 0;
    /// This one thing with everything that is stored in it. If it is in a group the others stay joined. It counts as gone
    /// from now on, for every function here, although the game needs until the end of the frame. Also for one that is
    /// gone already.
    virtual void destroy(Thing) = 0;

    // ---- how a group stands. One that is not live is nobody's here: it does not act, it is not saved with my player's
    // things when the scene ends, and the "clear" buttons spare it while somebody holds it.

    /// The game and my player do with it what they want. From where it is, with this velocity. My player or an enemy can
    /// have it in his hand already.
    virtual void make_live(Thing, Vec3 velocity) = 0;
    /// Solid and visible, moved by move() only. My player can grab it.
    virtual void put_on_rails(Thing) = 0;
    /// The game has let go of something in a group on rails, and it falls: a fuse that comes out of its box. Asked for
    /// each of them in every frame.
    virtual bool off_the_rails(Thing) = 0;
    /// Not there for anybody.
    virtual void park(Thing) = 0;
    /// My player has taken this out of a bag that stands here for somebody else: where it was, and in `all` whatever has come out of there with it, in the order in which it is written down. False: it is not known to
    /// have been in there.
    virtual bool lay_of(Thing bag, Thing what, Lay& out, std::vector<Thing>& all) = 0;
    /// Of these, which lay_of() has named: they are what this content says, by what they were made from and not by what my player has done with them since.
    virtual bool as_told(const std::vector<Thing>& all, const Content&) = 0;
    /// By this content of the bag what has come out of it here still lies in there, for its owner. `all`: as lay_of() has named them.
    virtual bool lies_in(const std::vector<Thing>& all, const Content& bag) = 0;
    /// Out of a bag that is my player's: what lies at this place is in the open now, in the order in which it is written down. False: something else lies there, or another number of it, and nothing has happened.
    virtual bool take_out(Thing bag, const Lay&, std::vector<Thing>& out) = 0;
    /// My player has put this into a bag that stands here for somebody else: where it lies. From now on it counts as one of the things that were built in there.
    /// `stack`: of rounds, of which each one is a thing for itself.
    virtual bool laid(Thing bag, Thing what, Into& out, bool& stack) = 0;
    /// This one, which is live, into a bag of my player's: to this place, on a stack of the same if there is one, else to the next free one. It glides there from where it is. False: there is no room for it.
    virtual bool put_in(Thing bag, Thing what, const Into&) = 0;
    /// What take_out() has just given, or what has come out together with something else, back to its place.
    virtual void put_back(Thing bag, const std::vector<Thing>&) = 0;
    /// Moves its group so that this thing is there.
    virtual void move(Thing, const Pose&) = 0;
    /// One thing of a group that stands on rails: not there for anybody, or there again.
    virtual void hide(Thing, bool hidden) = 0;
    /// Its group, on rails or parked, is seen inside of somebody's body from now on, or not any more. It touches nothing there, and can be
    /// gripped all the same. make_live() ends that.
    virtual void in_a_body(Thing, bool inside) = 0;
    /// Its group, on rails or parked: no hand of my player finds it, near or from afar, or hands find it again. make_live() ends that.
    virtual void out_of_reach(Thing, bool) = 0;
    /// This bag, on rails, is in the hand of somebody else, as far as is seen here: nothing meets it, and neither a pit nor a machine finds it. `reachable`: hands of my player find its grips and
    /// what is in it. make_live() ends that, and so does `on` = false: then it lies there.
    virtual void in_a_hand(Thing bag, bool on, bool reachable) = 0;
    /// Such a bag unfolds or folds up, as in the hand of its owner, with the signs that the game shows him. `held`: his hand is still on it. `at_once`: it has been so before it was seen here.
    virtual void show_open(Thing bag, const Opened&, bool held, bool at_once) = 0;
    /// It has not got there yet.
    virtual bool folds(Thing bag) = 0;
    /// A hand of my player, who is alive, is so near that it could be in it in the next moment.
    virtual bool near_a_hand(Thing bag) = 0;
    // ---- led: what somebody else has, and what stands here for it is a body of the physics of this machine all the same (docs/COMBAT.md, 14). It is not live: the game
    // does not count it as my player's, and who has the hand that pulls at it is not asked here.

    /// The game's physics moves the body of this one here, and what sticks in it can be joined to it: for the host an enemy.
    virtual bool moved_here(EntityId body) = 0;
    /// Its group, on rails or parked or mine until now, is awake from now on, and what a blade of it is in stays joined to it. put_on_rails(), park() and make_live() end
    /// that; with the last it goes on as it moves, and so does what it is joined to.
    virtual void lead(Thing) = 0;
    /// One thing of a group that is led is not seen, or is seen again. It is solid all the time.
    virtual void unseen(Thing, bool) = 0;
    /// Its group could strike somebody: it knows that it is a weapon. Of what has never stood here the game finds that out in the first frame in which it does, so that
    /// begins with this question.
    virtual bool can_strike(Thing) = 0;
    /// How a guest strikes with things of this kind. Unknown: it has to be loaded first.
    enum class Strikes : u8 { No, Blade, Gun, Unknown };
    virtual Strikes strikes(u16 def) = 0;
    /// The blade is in him from now on, as deep as it stands there, without a sound and without costing him anything. Of a group that is live or led.
    /// False: it finds no way through him.
    virtual bool adopt(Thing, const Cut&) = 0;
    /// The same with everything that the cut of this blade has done to him until now, out of an older object of the same thing.
    virtual void hand_over(Thing from, Thing to) = 0;
    /// Its blades come out of whom they are in, as if somebody had pulled them out.
    virtual void draw_out(Thing) = 0;
    /// They are in nobody any more on this machine, and nobody is told: on another one they go on in him.
    virtual void leave_in_him(Thing) = 0;
    /// The blades of other things come out of its group.
    virtual void comes_off_the_blades(Thing) = 0;

    /// Takes this one thing out of its group. False: the game does not let it go.
    virtual bool separate(Thing) = 0;

    // ---- the pictures of the other players: solid, and led by hand. The physics pushes before them what they meet.

    /// Its group, which is live, reaches into one of the pictures.
    virtual bool in_a_player(Thing) = 0;
    /// This one thing: they go through it from now on, or meet it as the game has made it.
    virtual void let_players_pass(Thing, bool) = 0;

    // ---- my player

    /// Its group goes out of each of his hands, his slots, his bags; afterwards it is in the open where it was seen. What
    /// else a hand holds stays in it.
    virtual void take_away(Thing) = 0;
    virtual void open_hand(Hand) = 0;
    /// Its group, which is live. False: the hand has not taken it.
    virtual bool put_in_hand(Hand, Thing) = 0;
    /// Its group, which is live and lies there: into a holster or a bag of what he wears or has in his hand. False: there is no room for it.
    virtual bool put_on_him(Thing) = 0;
    /// Where he is, a little above the floor. False, and `out` stays as it was: he is not up, or on his way in a tube.
    virtual bool stands_at(Vec3& out) = 0;

    // ---- what others have

    virtual std::unique_ptr<Picture> picture(EntityId, u16 def) = 0;
    virtual std::unique_ptr<Look> look(EntityId, u16 def) = 0;
    /// Something invisible of the size of the item that my player can grab. Again to move it. `on`: it hangs on another player, or an enemy has it,
    /// and this says where. On a player it feels like a pocket of my player's own, and what is drawn of that pocket stays around it: `moved` says how
    /// far the thing was moved to his clothes, in the space of the link of his body. An enemy's is found by its own grab points, as by the host.
    /// `like`: the real object that is put aside here for it, or 0: some are of another size than their prefab.
    virtual void set_handle(EntityId, u16 def, const Pose&, const Place* on, Vec3 moved, Thing like) = 0;
    virtual void no_handle(EntityId) = 0;
    /// Another player has locked this to a holster of his, and there is no handle for it: the pocket is drawn as a locked one, full when the thing hangs in it, also while it is empty. Said in
    /// every frame. `moved`: as with a handle.
    virtual void lock_pocket(const Place&, u16 def, Vec3 moved) = 0;

    /// As shown on this machine: a link of an enemy or of a player.
    virtual bool pose_of(EntityId body, int link, Pose& out) = 0;
    /// One of the people one can talk to. Who has not found him does not see him.
    virtual bool is_person(EntityId body) = 0;
    /// This is one of them whom my player has not found: he does not stand here, and he will not as long as this scene stands.
    virtual bool a_stranger(EntityId body) = 0;
    /// Where a slot of another player hangs, and the link of his body that it hangs on. False: he is not to be seen.
    virtual bool slot_pose(PeerId, u8 slot, Pose& out, Pose& body) = 0;
    /// His headset is off, his network is gone, or he is in a tube: nobody takes anything from him.
    virtual bool away(PeerId) = 0;
    /// What this one has in these hands while he is in a tube. Unseen: nothing of him has come out of it yet. Comes: it is seen with him,
    /// `moved` from where it is.
    enum class InTube : u8 { No, Unseen, Comes };
    virtual InTube in_tube(PeerId, u8 hands, Vec3& moved) = 0;
    /// Null: it has to be loaded first; ask again. The answer stays valid.
    virtual const Measures* measures(u16 def) = 0;
    /// This hand of mine has just taken it out of somebody's pocket.
    virtual void unholstered(Thing, Hand) = 0;
    /// One of my hands has just let go of it over a bag of somebody else's, and it has gone in there.
    virtual void holstered(Thing) = 0;
    /// Eyes of a player, mine included.
    virtual bool eyes(PeerId, Vec3& out) = 0;
    /// Host: the enemy who has it lets this player take it.
    virtual bool let_player_take(Thing, PeerId) = 0;
    /// Host, on a network tick: a sample of this enemy is taken now, and of what is in his hands.
    virtual bool sample_due(EntityId enemy) = 0;
    /// Time between two of them.
    virtual double sample_interval(EntityId enemy) = 0;
    /// Host: a hand of a player holds a blade that is in the body of this one. Said for as long as it is so.
    virtual void led_by_a_blade(EntityId enemy) = 0;

    // ---- the scene

    /// This store sells to everybody, and stands open here.
    virtual bool sells(u8 store) = 0;
    /// It is a box as the stores sell them, and that place is inside of one that is shut for my player: he sees neither shelf nor counter there.
    virtual bool on_a_shut_shelf(u16 def, const Vec3&) = 0;
    /// Goods of a common store for which nobody has paid are my player's from now on. `by_itself`: he has done nothing for that. Whoever had them is gone or has given them back, or it is
    /// all over.
    virtual void comes_to_me(Thing, bool by_itself) = 0;
    /// Everybody keeps what is his when he leaves the session: the hub, where things come from a player's own stash.
    virtual bool belongings_stay_with_their_owner() = 0;
    /// The game's own function behind a "clear" button.
    virtual void clear(Clear) = 0;
};

}  // namespace coop::items
