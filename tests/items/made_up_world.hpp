// A made-up game for the core of the items: objects that can be joined, stored, held, worn, that fall asleep, fall
// apart, are eaten by pits, and are made in several frames or not at all. One World is one machine.
//
// Every real thing has a soul: a number that stays with it wherever it goes, also as a round in a magazine, in a box or
// in a bag, and also in the copies of it that stand on other machines. So a test can say that a thing exists once, and
// where.
#pragma once

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "base/bytes.hpp"
#include "game/items/core.hpp"
#include "net/random.hpp"

namespace coop::items {

using Soul = u32;
using net::Random;

enum Def : u16 { kGun, kMagazine, kSight, kRound, kBag, kBox, kBelt, kJunk, kCard, kDefs, kGoods };  // kCard: the way out hangs on it. kGoods: a store sells it, and no level puts it out
const char* name_of(u16 def);

/// How bad this world is to the mod.
struct Mischief {
    int slowest_build = 1;       // frames
    double build_fails = 0;      // share of the tries
    double stacks = 0;           // how often a round that goes into a bag goes onto those that are in there
    double changes_fail = 0;     // of the tries to change a bag that stands there: then another one is made
    int slowest_ghost = 0;       // frames until a picture is complete that was not filled from an object
    double ghost_fails = 0;      // share of the items without any picture
    double restless = 0;         // chance per second that an object on rails falls apart by itself
    double pit = 0;              // chance per second that something that lies around is destroyed, on rails or not
    double refuses_to_split = 0; // share of the separations that the game does not do
    double silent_births = 0;    // share of the new things of which nobody knows what they came out of
    double lets_loose = 0;       // chance per second that the game lets go of something that stands on rails
    double spills = 0;           // chance per second that a round falls out of a gun that lies there open, on rails or not
    float trembles = 0;          // metres: what lies there never comes to rest quite
    u16 monster = 0xFFFF;        // things of this kind are larger than anything that can be sent
};

/// What became of things for good, over all machines.
struct Ledger {
    enum class Fate : u8 {
        There,  // exists once
        Gone,   // was used up
        Open,   // nobody can say: used up by somebody who turned out not to have it, or lost with a machine or a scene
    };
    std::map<Soul, Fate> fate;
    std::map<Soul, std::string> story;
    /// May exist twice: its machine disappeared before it could say what it had done.
    std::set<Soul> torn;
    /// Nobody knows what it came out of, and the mod had to guess.
    std::set<Soul> guessed;
    /// The game never lets them be lost.
    std::set<Soul> cards;
    /// Something with these in it could only be made from its definition.
    std::set<Soul> left_out;
    Soul last = 0;

    Soul create(const char* how) {
        fate[++last] = Fate::There;
        story[last] = how;
        return last;
    }
    void set(Soul s, Fate f, const char* how) {
        if (fate[s] == Fate::Open && f == Fate::Gone) f = Fate::Open;
        fate[s] = f;
        story[s] += std::string("; ") + how;
    }
    void leave_out(Soul s, const char* how) {
        set(s, Fate::Open, how);
        left_out.insert(s);
    }
};

struct Object {
    Thing id = 0;
    Soul soul = 0;
    u16 def = 0;
    Origin origin = Origin::Play;
    u64 key = 0;

    // its state
    std::vector<Soul> rounds;         // in a magazine, a gun, a box; the last one is on top
    bool laser = false;
    bool hangs = false;               // a bag that somebody has fixed in the air
    bool open = false;                // or that is open in his hand
    int written = 0;                  // which one of its group it is where the bag is written down
    int cell = -1;                    // the first of a group in a bag: its place in there
    bool in_a_terminal = false;       // that fills it: there nothing goes home
    bool in_a_slot = false;           // a hand pushes it in, and the game has switched it off for so long
    bool plugged = false;             // in a socket, which has switched off what would bring it home
    bool half_in = false;             // a magazine that is not locked in its gun
    bool plain = false;               // made from its definition, because the rest could not be made
    bool handled = false;             // by the mod
    std::vector<Thing> stored;        // in this bag or belt
    u8 store = 0;                     // goods: of this one, and nobody has paid for them yet …
    int price = 0;
    bool paid = false;                // … or somebody has
    Pose home;                        // there it flies when it leaves the store

    // where it is
    std::vector<Thing>* group = nullptr;  // shared by all that are joined; null: alone
    Thing inside = 0;                 // the bag
    int slot = -1;                    // of my player, for the first of its group
    int tied = -1;                    // the holster to which my player has locked it, for the first of its group
    double back_at = 0;               // then the game has waited long enough for his hand
    bool stash = false, worn = false;
    EntityId enemy = 0;
    EntityId sticks_in = 0;           // a blade, in somebody's body
    Thing on_it = 0;                  // … or in another thing, which goes along with it
    Pose sticks_at;
    Pose pose;
    Vec3 velocity;
    double moves_until = 0;           // physics
    double settles_at = 0;            // its bolt
    bool teleported = false;
    std::optional<Pose> trembles_around;

    // what the mod has done to it
    enum class Stand : u8 { Live, Rails, Parked, Led } stand = Stand::Live;
    bool hidden = false;
    bool unseen = false;              // it is led, and what is seen is its picture in a hand
    bool soft = false;                // it touches nothing
    /// The game would put it into my player's stash when the scene ends. The marker of the mod says no.
    bool marked = false;
    bool loose = false;               // the game has made its body fall although it stands on rails
    bool shut = false;                // no hand of my player finds it
    bool in_hand = false;             // of somebody else, and it is a bag: it has no shapes …
    bool reachable = false;           // … but for a hand that is near
    double folds_until = 0;
    bool shows_lock = false;
    bool passes = false;              // the pictures of the other players go through it
    bool doomed = false;              // destroyed; the game needs until the end of the frame
    bool left = false;                // the game has destroyed the bag that it was in: it stays there, and nobody can reach it
    double born = 0;
    Thing from = 0;
    bool told = false;                // births()
};

class World final : public Port {
public:
    World(u64 seed, Ledger& ledger, const char* name) : random(seed), ledger(ledger), name(name) {}
    ~World() override;

    Random random;
    Ledger& ledger;
    const char* name;
    Mischief mischief;
    std::map<Thing, Thing> misnamed;  // of each of these the game says that it is joined to that one, which does not have it
    int asked_misnamed = 0;
    std::set<Soul> did_not_split;  // what was joined when the game refused to take something apart; whoever asks empties it
    std::set<Soul> out_of_a_lying_bag;  // somebody else has got it out of a bag of my player's that he had let go of
    double now = 0;
    /// Asked before something is used up or joined, like the guards that the mod puts into the game.
    std::function<bool(Thing)> secure = [](Thing) { return true; };
    /// The enemies have noticed that one of them has it no more.
    std::function<void(Thing)> torn_away = [](Thing) {};
    std::function<bool(Thing)> sure = [](Thing) { return true; };
    std::function<Pose(PeerId)> body = [](PeerId) { return Pose{}; };
    std::set<PeerId> no_body;  // dead, or a grinder has taken him: nothing is to be seen of him
    std::set<PeerId> away_;    // his headset is off
    std::set<EntityId> persons;    // one can talk to them
    std::set<EntityId> strangers;  // among those who are somebody at the others': they do not stand here
    static constexpr EntityId kMyOwn = 0xFFFFFFF0;  // in stab(): somebody whom only this machine has
    std::map<PeerId, std::optional<Vec3>> born_;  // he is in a tube: how far from where it is his hand is seen; nothing: it is not yet
    double sizes_known_at = 0;
    std::vector<Soul> out_of_holsters;  // what a hand has taken out of one, by the sound of it
    std::vector<Soul> into_his_bags;    // what has gone into the bag of somebody else, by the sound that the mod makes
    std::function<bool(EntityId, Pose&)> enemy_pose = [](EntityId, Pose&) { return false; };
    /// What a picture knows of its item: the soul that its owner has written with write_look(). 0: nothing yet.
    std::function<Soul(EntityId)> look_of = [](EntityId) { return Soul(0); };
    std::function<void(EntityId, Soul)> write_look = [](EntityId, Soul) {};
    std::function<bool(Thing)> spared = [](Thing) { return false; };
    /// The picture of another player stands there.
    std::function<bool(Vec3)> player_at = [](Vec3) { return false; };
    /// Which stores sell to everybody and stand open here. The others that are there are my player's own.
    std::function<bool(u8 store)> sells_here = [](u8) { return false; };
    /// Inside of a store of which my player sees nothing.
    std::function<bool(const Vec3&)> shut_at = [](const Vec3&) { return false; };
    /// Goods for which nobody has paid are his from now on; whether he has done something for it.
    std::function<void(Thing, bool by_itself)> came = [](Thing, bool) {};
    /// It has left the store unpaid: the game brings it home, if this machine is asked for it, and its merchant complains.
    std::function<bool(Thing)> may_fly_home = [](Thing) { return true; };
    int complaints = 0;
    /// All that is in it by what the registry says. A round can have fallen out of what stands here for it, and is in there all the same.
    std::function<std::map<Soul, int>(Thing)> told_of = [](Thing) { return std::map<Soul, int>(); };
    PeerId self = 0;
    bool hub = false;

    /// Blades and guns strike enemies, and on the machine that moves these what is in them is joined to them.
    bool blades = false;
    bool bayonets = false;  // what is no magazine on a gun cuts
    /// Whoever grips what sticks in somebody has it in there until he pulls it out.
    bool pulls_slowly = false;
    int adopted = 0, handed_over = 0, left_in_him = 0, came_off = 0;
    std::map<EntityId, int> led_by_blades;  // so often was said of this enemy that a hand holds a blade in him
    bool black = false;  // my player sees nothing

    /// What the mod did against the contract of the port.
    std::vector<std::string> crimes;

    // ---- what the game and the player do
    Object& make(u16 def, Vec3 at, Origin origin = Origin::Play, u64 key = 0, Soul soul = 0);
    Object* find(Thing);
    Object* find_soul(Soul, bool live_only = false);
    struct Lies {
        int cell;
        std::vector<std::vector<u8>> all, sorted;
        std::vector<Soul> souls;
        Thing here = 0;
        bool out = false;
    };
    /// What lies in a bag by what is written about it. False: it is none.
    static bool cells_of(Bytes payload, Soul& bag, bool& hangs, bool& open, std::vector<Lies>& out);
    bool can_grip(const Object&) const;
    std::vector<Thing> in_reach();
    std::vector<EntityId> handles_in_reach();
    /// `tears`: what an enemy has comes out of his hand. Else both have a hand on it.
    bool grab(int hand, Thing, bool tears = true);
    /// Now he pulls hard enough. True: an enemy had his hand on what he holds, too.
    bool tear(int hand);
    bool grab_handle(int hand, EntityId);
    /// More of the same kind into the same hand.
    bool scoop(int hand, Thing);
    void release(int hand, bool throws = false);
    bool store(int hand, int slot);
    /// Locks what is in this holster to it, or not any more. Not everything can be locked.
    bool lock(int slot);
    bool pouches = false;  // bags that go into a holster and can be locked to it, too; and so can cards
    static bool can_be_locked(u16 def) { return def == kGun || def == kSight || def == kJunk; }
    /// He takes off what this empty holster is on, and puts on something else.
    bool other_belt(int slot);
    /// How this one of another player is drawn, whatever has a handle there.
    enum class Pocket : u8 { Plain, LockedAndEmpty, LockedAndFull };
    Pocket pocket(PeerId who, int slot) const {
        const auto it = locked_.find({who, u8(slot)});
        return it == locked_.end() || now - it->second.at >= 0.05 ? Pocket::Plain : it->second.full ? Pocket::LockedAndFull : Pocket::LockedAndEmpty;
    }
    /// The bag in his hand: open, or shut again.
    bool open_bag(int hand);
    /// The bag in his hand hangs in the air from now on, where he lets go of it; or not any more.
    bool hang_up(int hand);
    /// What the hand holds goes into a slot, as a card does: it is switched off, and the hand moves a copy of the slot's own. And out again.
    Thing into_a_slot(int hand);
    void out_of_the_slot(int hand, Thing);
    /// What the hand holds goes into a socket, as a chip does, and he lets go of it. Whoever grips it there pulls it out.
    Thing plug_in(int hand);
    /// What he holds sticks in an enemy, and he lets go of it.
    bool stab(int hand, EntityId enemy, bool lets_go = true);
    /// A blade that stands here goes into him, whoever has it, or comes out.
    void goes_into_him(Thing, EntityId enemy);
    void comes_out_of_him(Thing);
    bool draw(int hand, int slot);
    /// With the trigger: of a stack of rounds the first one, and the rest stays in there.
    bool draw_one(int hand, int slot);
    bool put_in_bag(int hand, Thing bag);
    bool put_in_stash(int hand);
    bool take_from_bag(int hand, Thing bag, size_t which = 0);
    /// With the trigger: of a stack of rounds the first one, and the rest stays in there.
    bool take_one_from_bag(int hand, Thing bag, size_t which = 0);
    static constexpr int kFree = -2;  // the first cell that has nothing in it
    bool take_from_stash(int hand, size_t which = 0);
    /// Joins what the hand holds to that thing: a magazine or a sight to a gun. Asks the guards first. `asks`: also when it clips two magazines together,
    /// which the game can do in a hand without anybody being asked.
    bool join(int hand, Thing gun, bool half = false, bool asks = true);
    bool split(int hand);
    bool load(int hand, Thing into);
    bool eject(int hand);
    /// A round out of something that lies there, with the fingers: he does not grip the thing itself.
    bool pull(int hand, Thing from);
    bool fire(int hand);
    bool toggle_laser(Thing);
    bool open_box(int hand);
    /// A belt, or a bag on the back. What is in the pockets of a belt can be seen, what is in a bag cannot.
    bool wear(int hand);
    bool take_off(int hand, u16 def = kBelt);
    void push(Thing, Vec3 velocity);
    void use_up(Thing, const char* how);
    /// On the shelf of a store, as its own game puts it there.
    Object& put_on_sale(u8 store, Vec3 at, int price, Soul soul = 0);
    static constexpr float kStoreEnds = 1.8f;  // metres from the middle of the world: there all stores end
    bool for_sale(const Object& o) const { return o.def == kGoods && o.store && !o.paid; }
    /// He goes out with it. The script of the box brings it home, if it is his to do so.
    void carry_out(Thing);
    /// It scans the code and counts the money. False: not sure yet whether it is his.
    bool pay(Thing);
    /// Host: an enemy picks up what lies there, or lets go of what he has.
    bool enemy_can_take(Thing) const;
    void enemy_takes(Thing, EntityId enemy);
    void enemy_drops(Thing);
    void step(double now, double dt);  // physics, and the end of what was destroyed
    void look_at_enemies();            // once in a network tick
    void after_late();

    bool holds(int hand) const { return !hand_[hand].things.empty(); }
    EntityId handle(int hand) const { return hand_[hand].handle; }
    std::vector<Thing> in_hand(int hand) const { return hand_[hand].things; }
    Thing in_slot(int slot) const { return slot >= 0 && slot < 3 ? slot_[slot] : 0; }
    bool gripping[2] = {};
    bool dead = false;
    bool copies[3] = {};

    /// Where a hand of somebody is who stands there.
    static Vec3 hand_of(const Pose& body, int hand);

    /// Everything that is seen of this soul here: how many pictures.
    int pictures(Soul) const;
    struct Seen {
        int live = 0, rails = 0, ghosts = 0;
        int all() const { return live + rails + ghosts; }
    };
    std::map<Soul, Seen> seen() const;
    /// Every soul that exists here for real: live things, what is in them, and the stash.
    void souls(std::map<Soul, int>& count) const;
    std::string state_of(Thing) const;  // of its group, with everything that is in it, but for what only this player has
    void count_souls(const Object&, std::map<Soul, int>&) const;
    /// It is my player's: what is in a bag goes with that.
    bool live(const Object& o) const { return top(o).stand == Object::Stand::Live; }
    /// Of everything that a payload of save() says.
    static void count_souls(Bytes payload, std::map<Soul, int>&);
    /// Of goods, by what a payload of save() says.
    static bool paid_in(Bytes payload);
    /// Only the things that are joined in it, and not what is in them.
    static std::set<Soul> things_in(Bytes payload);
    std::string describe(Thing) const;
    bool ghost_shown(EntityId) const;
    Pose ghost_at(EntityId) const;
    bool has_handle(EntityId id) const { return handles_.count(id) > 0; }
    Pose handle_pose(EntityId id) const { return handles_.at(id).pose; }
    /// The player on whom it hangs in a pocket; kNoPeer: it is not in one.
    PeerId handle_in_a_pocket_of(EntityId id) const { return handles_.at(id).pocket_of; }
    /// How far the pocket around it goes to his clothes with it, in the space of the link of his body.
    Vec3 pocket_moved(EntityId id) const { return handles_.at(id).moved; }
    const std::map<Thing, std::unique_ptr<Object>>& objects() const { return objects_; }
    std::vector<Thing> stash() const;

    /// The scene ends: what goes along with the player, and what the game puts into his stash.
    struct Luggage {
        struct Piece {
            Soul soul;
            u16 def;
            std::vector<Soul> rounds;
            bool laser;
            std::vector<Piece> stored, joined;
            bool tied = false;
        };
        std::vector<Piece> hands[2], slots[3], stash, worn;
        void souls(std::map<Soul, int>& count) const;
    };
    Luggage end_scene();
    /// If it ended now.
    Luggage goes_along() const;
    bool goes_along(Thing) const;
    /// On my player, in any way.
    bool has_room_for(Thing) const;
    void unpack(const Luggage&);
    /// Whoever looks now has never been here: everything that stands here is news.
    void tell_again();

    // ---- the port
    void births(std::vector<Born>& out) override;
    void held(Hand, std::vector<Thing>& out) override;
    EntityId handle_in(Hand hand) override { return hand_[hand].handle; }
    bool grasping(Hand hand) override { return !dead && gripping[hand] && !holds(hand) && !hand_[hand].handle; }
    void in_slots(std::vector<Thing>& out) override;
    Spot where(Thing) override;
    void group(Thing, std::vector<Thing>& out) override;
    void stored_in(Thing, std::vector<Thing>& out) override;
    /// These are out of a pack that only this player has.
    std::set<Soul> only_mine;
    std::set<Soul> nothing_like_it;  // rounds of these that fit into nothing that the others have
    std::set<Soul> told_as_another;  // an enemy has it, or has had it last
    bool more_here() override { return !only_mine.empty(); }
    bool only_here(Thing) override;
    bool strange(Thing) override;
    u16 tell_as_another(Thing, bool on) override;
    bool irreplaceable(Thing) override;
    bool card(Thing t) override { return irreplaceable(t); }
    bool hangs(Thing) override;
    bool opened(Thing, Opened&) override;
    Pose pose(Thing) override;
    bool jumped(Thing) override;
    bool asleep(Thing) override;
    bool stuck_in(Thing, Cut&) override;
    bool moved_here(EntityId whom) override {
        Pose at;
        return blades && self == 0 && whom != rep::kNoEntity && whom != kMyOwn && enemy_pose(whom, at);
    }
    void lead(Thing) override;
    void unseen(Thing, bool) override;
    bool can_strike(Thing) override;
    Strikes strikes(u16 def) override { return !blades ? Strikes::No : def == kGun ? Strikes::Gun : def == kJunk || (def == kSight && bayonets) ? Strikes::Blade : Strikes::No; }
    bool adopt(Thing, const Cut&) override;
    void hand_over(Thing from, Thing to) override;
    void draw_out(Thing t) override { comes_out_of_him(t); }
    void comes_off_the_blades(Thing t) override {
        for (auto& [id, o] : objects_)
            if (o->on_it && contains_(group_of(t), o->on_it)) o->on_it = 0, o->moves_until = now + 0.3, came_off++;
    }
    /// It is stabbed into another thing here.
    void goes_into(Thing blade, Thing other);
    static bool contains_(const std::vector<Thing>& all, Thing t) { return std::find(all.begin(), all.end(), t) != all.end(); }
    void leave_in_him(Thing t) override {
        for (Thing m : group_of(t))
            if (Object* o = alive(m); o && o->sticks_in) o->sticks_in = 0, left_in_him++;
    }
    u32 mark(Thing) override;
    bool at_rest(Thing) override;
    void save(Thing, const Content* before, Saved& out, bool alone) override;
    Progress build(u32 job, const BuildOrder&, std::vector<Thing>& out) override;
    void cancel_build(u32 job) override { builds_.erase(job); }
    bool is_bag(Thing) override;
    Progress follow(u32 job, Thing bag, const Changes&) override;
    void destroy(Thing) override;
    void make_live(Thing, Vec3 velocity) override;
    void put_on_rails(Thing) override;
    bool off_the_rails(Thing) override;
    void park(Thing) override;
    void move(Thing, const Pose&) override;
    void hide(Thing, bool hidden) override;
    void in_a_body(Thing, bool inside) override;
    void out_of_reach(Thing, bool) override;
    void in_a_hand(Thing, bool on, bool reachable) override;
    void show_open(Thing, const Opened&, bool held, bool at_once) override;
    bool folds(Thing) override;
    bool lay_of(Thing bag, Thing what, Lay&, std::vector<Thing>& all) override;
    bool as_told(const std::vector<Thing>& all, const Content&) override;
    bool lies_in(const std::vector<Thing>& all, const Content& bag) override;
    bool take_out(Thing bag, const Lay&, std::vector<Thing>& out) override;
    bool laid(Thing bag, Thing what, Into&, bool& stack) override;
    bool put_in(Thing bag, Thing what, const Into&) override;
    void put_back(Thing bag, const std::vector<Thing>&) override;
    bool near_a_hand(Thing) override;
    bool separate(Thing) override;
    bool in_a_player(Thing) override;
    void let_players_pass(Thing, bool) override;
    void take_away(Thing) override;
    void lock_pocket(const Place& p, u16, Vec3) override { locked_[{p.tied.who, p.tied.at}] = {now, p.locked()}; }
    void open_hand(Hand) override;
    bool put_in_hand(Hand, Thing) override;
    bool put_on_him(Thing) override;
    bool stands_at(Vec3&) override;
    std::unique_ptr<Picture> picture(EntityId, u16 def) override;
    std::unique_ptr<Look> look(EntityId, u16 def) override;
    void set_handle(EntityId, u16 def, const Pose&, const Place* pocket, Vec3 moved, Thing like) override;
    void no_handle(EntityId) override;
    bool pose_of(EntityId, int link, Pose&) override;
    bool is_person(EntityId id) override { return persons.contains(id) || strangers.contains(id); }
    bool a_stranger(EntityId id) override { return strangers.contains(id); }
    bool slot_pose(PeerId, u8 slot, Pose&, Pose& body) override;
    bool away(PeerId p) override { return away_.count(p) > 0; }
    InTube in_tube(PeerId p, u8, Vec3& moved) override {
        const auto he = born_.find(p);
        if (he == born_.end()) return InTube::No;
        if (!he->second) return InTube::Unseen;
        moved = *he->second;
        return InTube::Comes;
    }
    const Measures* measures(u16 def) override;
    void unholstered(Thing, Hand) override;
    void holstered(Thing t) override {
        if (const Object* o = alive(t)) into_his_bags.push_back(o->soul);
    }
    bool eyes(PeerId, Vec3&) override;
    bool let_player_take(Thing, PeerId) override;
    bool sample_due(EntityId enemy) override { return (u32(now * 36) + enemy) % 4 == 0; }
    double sample_interval(EntityId) override { return 4.0 / 36; }
    void led_by_a_blade(EntityId enemy) override { led_by_blades[enemy]++; }
    bool sells(u8 store) override { return sells_here(store); }
    bool on_a_shut_shelf(u16 def, const Vec3& p) override { return def == kGoods && shut_at(p); }
    void comes_to_me(Thing t, bool by_itself) override { came(t, by_itself); }
    bool belongings_stay_with_their_owner() override { return hub; }
    void clear(Clear) override;

    /// What the game itself has destroyed goes now. Until then it looks as if nothing had happened to it.
    void frame_is_over();

    int builds = 0, failed_builds = 0, saves = 0, let_pass = 0;
    int filled = 0, emptied = 0;  // things made in a bag that stood here already, or destroyed
    bool bags_open_off_the_back = false;
    std::vector<double> clears;  // when the game has cleared the scene
    /// What was used up here, and when.
    std::vector<std::pair<double, Soul>> finished;

    /// All that is one with it, the first one first.
    std::vector<Thing> group_of(Thing) const;

private:
    friend class FakePicture;
    std::set<Thing> started_;  // the game has found out that it is a weapon
    struct HandState {
        std::vector<Thing> things;  // one of each group
        EntityId handle = 0;
        double opens_at = 1e9;      // the mod has put something into it, and he does not keep it closed
    };
    struct Handle {
        Pose pose;
        u16 def;
        PeerId pocket_of;
        Vec3 moved;
    };

    /// What a hand has taken out of a bag at once.
    struct Taken {
        Thing bag = 0;
        int cell = 0;
        bool one = false;
        std::vector<Thing> things;
        std::vector<std::vector<u8>> as_made;
    };
    void note_taken(const Object& bag, int cell, bool one, const std::vector<Thing>& things);
    std::vector<Taken> taken_;

    Object* alive(Thing);
    const Object* alive(Thing) const;
    void crime(const std::string& what) { crimes.push_back(std::string(name) + ": " + what); }
    void nothing_sticks(Thing, bool its_own);
    void lay_into(Object& bag, Object& lead, int cell = kFree);
    void leave_group(Object&);
    void join_groups(Object&, Object&);
    void drop_from_hands(Thing);
    void set_group_pose(Thing by, const Pose&);
    void comes_apart(const std::vector<Thing>& stack);
    void shares_its_fate(const Object& into, const Object& what);
    int hand_with(const Object& leads) const;
    bool goes_into(const Object& leads, int slot) const;
    Object* bag_for(const Object& leads) const;
    void go_back(Object& lead);
    static bool stays_there(const Object& o) { return o.in_a_terminal || o.in_a_slot || o.hangs || o.plugged; }
    bool flies_home(const Object& lead) const;
    void doom(Object&, bool by_the_game = false);
    void finish(Soul, bool mine, const char* how);
    void write_object(std::vector<u8>&, const Object&, bool alike = false) const;
    bool is_strange(const Object&) const;
    Soul told_round(Soul) const;
    mutable std::map<Soul, Soul> instead_of_;
    std::vector<Thing> what_all_have(Thing) const;  // of its group
    Object* read_object(Reader&, const Pose&, bool plain, bool copy);
    Object& put(Soul, u16 def, const Pose&);
    Object& come_out(Soul, u16 def, const Object& from);
    const Object& top(const Object&) const;
    Pose comes_out_at(const Object& bag) const;
    bool never_lost(const Object&) const;
    Luggage::Piece pack(const Object&) const;
    Object& unpack(const Luggage::Piece&, Vec3 at);

    std::map<Thing, std::unique_ptr<Object>> objects_;
    std::vector<Thing> destroyed_;  // by the buttons of the game, in this frame
    std::vector<std::unique_ptr<std::vector<Thing>>> groups_;
    Thing last_ = 0;
    HandState hand_[2];
    std::vector<Thing> torn_;  // out of an enemy's hand, and nobody has noticed it yet
    Thing slot_[3] = {};
    struct Locked {
        double at = 0;  // when that was said last
        bool full = false;
    };
    std::map<std::pair<PeerId, u8>, Locked> locked_;
    std::map<EntityId, Handle> handles_;
    std::map<u32, int> builds_;  // frames left
    std::map<EntityId, class FakePicture*> pictures_;
    double dt_ = 0;
};

}  // namespace coop::items
