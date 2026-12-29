// The core of the items: compares what the game has with what the registry says, once at the start of a frame
// (what others did → the game) and once at its end (what my player did → the registry). The states that an item goes
// through on a machine, and when something may be told to the others: docs/ITEMS.md, section 2.
//
// Files: core.cpp (entities, claims, what other features ask), watch.cpp (the end of a frame), show.cpp (its start).
#pragma once

#include <functional>
#include <initializer_list>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

#include "base/math.hpp"
#include "base/mutation.hpp"
#include "game/items/fields.hpp"
#include "game/items/items.hpp"
#include "game/items/port.hpp"
#include "game/schema.hpp"
#include "rep/replicator.hpp"

namespace coop::items {

/// Times in seconds.
struct Tuning {
    double settle = 0.2;          // so long a gun may take to come to rest after it has left the hand
    double busy = 0.5;            // so long a thing stays reserved after the last secure()
    double comes = 90;            // so long after my player sees again a guest can still be on his way here
    double refresh_joined = 0.3;  // in the hand: something was joined to it or taken off
    double refresh_held = 5;      // in the hand: something else about it has changed
    double refresh_lying = 0.3;   // the same while others see the real one
    double glance = 0.1;          // so often a sleeping thing is asked whether it has woken up
    double look = 0.5;            // so often everything is compared, whether something was heard of it or not
    double look_private = 0.25;   // so often things in bags are looked for
    double look_alone = 2;        // so often everything is looked for without a session
    double reach = 1;             // so long a hand waits for what it is closed around
    double after_loss = 0.4;      // no claim by a mere touch right after somebody else has got it
    double vanished = 1.5;        // the object of somebody else's item is gone here, and he says nothing
    double ghost_kept = 3;        // after the real one is shown again
    double longest_pause = 8;     // between two tries to build what fails
    double hand_over = 0.1;       // what is left of a jump at a change of owner shrinks with this time constant
    double fly_home = 0.05;       // … and with this one on the way into the holster to which it is locked: about the fifth of a second of the game
    double parting = 3;           // so long a player who leaves waits for things that do not let him go
    double goes_home = 3;         // so long after the end of a session the grinder can still come for him
    double write_again = 10;      // so long nothing is written down that the registry has not taken
    double end_announced = 5;     // keep_shown() and used_up() count for an end that comes within this time
    double remains = 2;           // and then what is seen of it stays so long at most
    double settling = 0.3;        // so long nobody asks what a thing does that the mod has just put somewhere
    double passes = 0.5;          // so long something that comes into a bag comes from where one of its kind was seen last
    double unfolds = 0.2;         // a bag
    double just_shut = 0.5;       // so long somebody can still have seen it open
    double no_answer = 3;         // so long my hand keeps what it has taken out of a friend's bag
    double coming = 0.25;         // so long what has gone out of a bag is still seen in there, if it is not yet seen where it is
    double his_word = 1;          // what falls out of a friend's gun here has done so there: that long he has to say it
    int announce_per_frame = 3;   // things that lie around; what my player has goes first and does not count
    int let_pass_per_frame = 8;   // the loot of a level comes all at once
    float thrown = 1;             // metres per second: so fast it comes from a machine whose player has thrown it
    float rest_reach = 0.01f;     // metres: what has not gone farther than that …
    double rest = 0.25;           // … for so long lies there
};

/// What should not happen, counted for the log and the tests.
struct Troubles {
    u32 malformed = 0;     // fields that cannot be read
    u32 not_finite = 0;    // poses that are no numbers
    u32 build_failed = 0;
    u32 given_up = 0;      // items that could not be built at all and were ended
    u32 mixed_groups = 0;  // groups in the game with things of two owners
    u32 unwritten = 0;     // contents that the registry did not take
    u32 strange_groups = 0;  // things that the game joins to something that does not have them
};

class Core {
public:
    explicit Core(Port& port, const Tuning& tuning = {});
    ~Core();
    Core(const Core&) = delete;
    Core& operator=(const Core&) = delete;

    // ---- life
    /// `alone_until_now`: a guest who is still in a scene of his own, which was not loaded for the host's world.
    void session_started(rep::Replicator&, bool alone_until_now);
    /// What is mine stays as an ordinary thing of the game, and what the scene has placed on this machine. In the hub the others
    /// have the rest; elsewhere everything stays that has been in the host's world. All else vanishes.
    /// `for_good`: else only this feature stops here, and what is not mine stays with the others. When it comes back in the same
    /// session, session_started(), world_opened(), resynced() and scene_built() are called again.
    void session_ended(bool for_good);
    /// The scene of the last world still stands, but nothing in it can be taken any more. What is mine by the last word
    /// of the registry goes with my player or into his stash, everything else stays behind: so each thing goes with one
    /// player at most.
    void world_opened();
    /// The scene that stands is the one of the open world, and everything that it makes by itself is there.
    void scene_built();
    /// All things of the game are gone or about to go.
    void scene_leaving();

    // ---- registry, only for entities of kind kItem
    void spawned(rep::Entity&);
    void despawned(rep::Entity&);
    void owner_changed(rep::Entity&, PeerId before, Bytes args);
    void state_changed(rep::Entity&, rep::FieldId);
    void streamed(rep::Entity&, rep::FieldId);
    void refused(std::span<rep::Entity* const>);
    void resynced();
    bool approve(PeerId who, std::span<rep::Entity* const>, Bytes args);
    /// `at`: host time, when he has sent it.
    void event(rep::Entity* about, rep::EventKind, Bytes, PeerId from, double at);
    void peer_left(PeerId);
    float priority(const rep::Entity&, PeerId receiver);

    // ---- what the mod has to know (mod::Module): how the others may use an item, and of which events this is told
    static rep::KindRules rules();
    static constexpr std::initializer_list<rep::EventKind> kEvents{game::kAsk, game::kClearItems, game::kOutOfBag};

    // ---- frame. `now`: monotonic seconds, the same in both calls
    void update(double now);
    /// `black`: my player sees nothing.
    void late(double now, bool black = false);
    /// One piece of heavy work, the most urgent. False: there is nothing to do in this frame any more.
    bool work();
    /// Seconds of head start in the work queue; minus infinity: nothing waits.
    float urgency();

    // ---- items.hpp, with things instead of objects
    EntityId entity_of(Thing) const;
    bool mine(Thing) const;
    bool secure(Thing);
    void take_first(std::vector<Thing>, std::function<void(bool ours)> then);
    bool wake(Thing);
    struct Stand {
        Standing::As as = Standing::As::Nothing;
        Thing thing = 0;
    };
    Stand stand_of(EntityId) const;
    Picture* picture_of(EntityId) const;
    InHand in_hand(Hand hand) const { return in_hand_[hand]; }
    bool carried_by_me(Thing);
    /// Where another player has it in his hand.
    std::optional<Pose> in_a_friends_hand(Thing) const;
    PeerId last_in_hand(EntityId) const;
    bool is_item(Thing t) const { return known(t) != nullptr; }
    bool settling(Thing) const;
    /// A "clear" button leaves it alone: somebody holds it or wears it, my player included. When a guest's machine clears up, everything that does not count as his, too: also
    /// what a lesson has put out for him alone. 0: something of the game that is no item.
    bool spared(Thing);
    void drop_everything();
    void leave_cards();
    void open_hand(Hand);
    bool part_with_everything();
    void keep_shown(EntityId);
    void used_up(EntityId);
    bool with_enemy(Thing, EntityId enemy, Place::Kind, int at, const Pose&);
    void let_go(Thing);
    bool give(Thing, PeerId to, Hand hand);
    void keyed(Thing, u64 key);
    Thing find_keyed(u64 key) const;
    EntityId entity_with_key(u64 key) const;
    bool announced() const { return in_world() && stands_ && !waiting_; }
    /// It counts as my player's, wherever it has come from: made here, taken from somebody or off show, bought.
    bool taken(Thing) const;
    void release(Thing);

    // ---- the goods of the common stores, for the feature of the stores
    /// f(store, thing or 0, entity or 0) for every box that a store sells and nobody has paid for: each that stands here, whoever has it and whether the
    /// others have heard of it or not, and each of which there is no object here. Not for what is about to go.
    template <class F>
    void each_for_sale(F&& f) {
        for (const auto& item : items_)
            if (const Item& l = *item; !l.up && l.place.unpaid) f(l.place.unpaid, stand_of(l.id).thing, l.id);
        for (const auto& [thing, k] : known_) {
            if (k.item || (k.real && !COOP_MUT("buried_boxes_are_for_sale")) || k.leftover || COOP_MUT("only_told_boxes_are_for_sale")) continue;
            if (const Spot spot = port_.where(thing); spot.goods != Spot::Goods::None) f(spot.store, thing, EntityId(rep::kNoEntity));
        }
    }
    /// Another number whenever one of those with an entity has come or gone, or is another object here.
    u64 for_sale_version() const;
    /// Goods of a store that does not sell here, also what is paid for there and has not left the shelf yet: nothing of it is to be seen, gripped or heard.
    bool unseen(EntityId) const;
    void clear(Clear);
    /// The game has just destroyed what lies there loose: for one of the buttons, or to put out a saved scene.
    void cleared(Clear what = Clear::Everything);

    // ---- led (docs/COMBAT.md, 14). Host only
    /// What stands here for this item, which a guest has, is a body of the physics from now on, and whoever has asked for that moves it. Also for one that is led already.
    /// 0: there is no object here that is made of the same things, or it is not ready: ask again.
    /// `in`: his hand says that its blade is in somebody. If he has said in which enemy, and it is only now that it stands here, it is in there too, without a word.
    Thing lead(EntityId, bool in = false);
    /// Back on its rails, or out of the world while the picture of it is in his hand. What it was in it is not in any more; `drawn`: because he has pulled it out.
    void lead_no_more(EntityId, bool drawn = false);
    /// The object is what is seen of it, or the picture in his hand.
    void show_led(EntityId, bool);
    /// His hand pulls at it here, or does not any more. That is some hundredths of a second behind what he says about its place.
    void pulled(EntityId, bool);
    /// f(EntityId, its thing, whether a hand of its owner has it) for all that are led: also what was mine and sticks in an enemy when somebody has got it.
    template <class F>
    void each_led(F&& f) const {
        for (size_t i = 0; i < reals_.size(); i++)
            if (const Real& r = *reals_[i]; r.led && r.of) f(r.of->id, thing_of(r, r.of->id), leader(*r.of).place.kind == Place::Kind::Hand && leader(*r.of).place.hands != 0);
    }
    /// What others have and what is quick, where it is seen here since the last update(): thrown, or swung.
    struct Quick {
        EntityId id = rep::kNoEntity;
        Vec3 at, velocity;
    };
    std::span<const Quick> quick() const { return quick_; }
    EntityId whole_of(EntityId id) const { const Item* i = find(id); return i ? leader(*i).id : id; }
    EntityId said_in(EntityId id) const { const Item* i = find(id); return i ? leader(*i).stuck.body : EntityId(rep::kNoEntity); }
    /// Which content its owner has said last. 0: it has none of its own.
    u64 identity_of(EntityId id) const { const Item* i = find(id); return i ? i->identity : 0; }
    /// In whom it sticks, as its owner has said it.
    Stuck stuck(EntityId id) const { const Item* i = find(id); return i ? leader(*i).stuck : Stuck{}; }

    /// World pose of an item as it is shown here.
    bool pose_of(EntityId, Pose& out) const;
    /// Everything that another player has in his hands or in a slot and that is seen of it here now: f(its picture, or null; the thing that stands
    /// for it, or 0; whether it hangs in a slot).
    template <class F>
    void each_shown_on(PeerId who, F&& f) const {
        for (const auto& item : items_) {
            const Item& l = leader(*item);
            const bool hangs = l.place.kind == Place::Kind::Slot;
            if ((!hangs && l.place.kind != Place::Kind::Hand) || l.place.who != who || item->live) continue;
            if (item->ghost_shown) f(item->ghost.get(), Thing(0), hangs);
            else if (item->shown_by) f(static_cast<Picture*>(nullptr), stand_of(item->id).thing, hangs);
        }
    }

    const Troubles& troubles() const { return troubles_; }
    void numbers(std::string& line) const;
    /// All that is known here about one item, for the log.
    std::string describe(EntityId) const;

private:
    struct Item;
    struct Real;
    static constexpr double kNever = std::numeric_limits<double>::infinity();

    /// A thing of the game.
    struct Known {
        Thing thing = 0;
        u16 def = 0xFFFF;
        Origin origin = Origin::Play;
        u64 key = 0;
        Item* item = nullptr;            // mine and announced
        Real* real = nullptr;            // stands for somebody else's item
        bool leftover = false;           // of a world or a session that is over, and not surely mine
        // neither of these: private, or nobody has heard of it yet
        u32 born = 0;                    // frame
        double born_at = 0;
        enum class Source : u8 { Unknown, Itself, Item } source = Source::Unknown;  // what it came out of; Itself: something private
        EntityId source_item = rep::kNoEntity;  // Item: this one, or the one that leads its group
        bool looked_at = false;          // it is known where it was before
        Thing inside = 0;                // the item in whose bag it was seen last
        Thing entering = 0;              // it was put into this one's bag, and that is not settled yet
        Thing untold_in = 0;             // it lies in there, and nobody else has heard of that: it hangs on what only this game has
        EntityId out_of = rep::kNoEntity;  // it was in the bag of this one, and that has not been said yet
        Thing out_from = 0;              // … of this object
        bool came_later = false;         // … not itself, but what it has come out of: the box that a round was in
        EntityId laid = rep::kNoEntity;  // my player has put it into a friend's bag, and this item is his now: until he has said where it is it stays in there
        u8 wish = 0;                     // … and its owner has been asked for it, or for what it has come out of since: the number of that
        int waits = 0;                   // for so many claims: only then it is certain that there is such a thing
        u32 mark = 0;                    // of the game, at the end of the last frame, while it waits for one of these
        bool changed = false;            // in this frame
        bool in_doubt() const { return !item && !real && (waits > 0 || out_from != 0); }
        /// It is in this bag, and the bag's content does not know that yet.
        bool new_in(Thing bag) const { return item || entering || in_doubt() || (looked_at && inside != bag); }
        /// It is in this bag, or was until this frame, and no content has ever said so.
        bool untold() const { return inside && untold_in == inside; }
        bool had = false;                // my player has had it on him
        bool as_another = false;         // Port::tell_as_another()
        bool pending = false;            // in the open, to be announced
        double not_before = 0;           // … the registry did not want it
        u32 seen = 0;                    // frame
        double next_look = 0;
        double put_there = -1;           // by the mod, when
        /// How the pictures of the other players meet it. New: as the game has made it, and nobody has decided yet. Held, by anybody, and Flies, out of a hand: it strikes
        /// them. Lies: they go through it.
        enum class Meets : u8 { New, Held, Flies, Lies } meets = Meets::New;
        Vec3 lay;                        // while it flies: there it was at `lay_since`, and has not gone far from there
        double lay_since = 0;
    };

    /// A group that was made for somebody else's items, or was mine before.
    struct Real {
        struct Member {
            Thing thing = 0;
            EntityId item = Content::kUnknown;  // kUnknown: comes along
            bool shows = false;                 // the item is shown by it
            bool hidden = false;                // in the game
            bool gone = false;                  // while the rest is led: it is somewhere else by now, and no shape of it is in here
        };
        std::vector<Member> members;
        u64 identity = 0;        // of the content that it is, exactly; 0: of none
        u32 mark = 0;            // of the game, for that
        Item* of = nullptr;      // whose `real` it is
        bool active = false;     // on rails; else parked
        bool inside = false;     // of somebody's body, and touches nothing
        bool shut = false;       // no hand finds it
        bool led = false;        // awake in the physics here, although it is somebody else's
        bool itself = false;     // … and seen while he has it in his hand
        bool pulled = false;     // … and his hand pulls at it
        bool displaced = true;   // the game has it somewhere else than where it was moved last
        bool plain = false;      // made from the definition only
        bool waits = false;      // for a guest who is still on his way here with it: nobody's until then
        bool broken = false;     // its things are not joined any more
        bool bag = false;        // it can be changed: it stays what it is made for, whatever is written there, and becomes that when it is wanted
        bool lacks = false;      // something of its content is out of it here, and nobody has said yet whether that counts
        bool bent = false;       // it is open or shut by the word of who holds it: when nobody does its content counts again
        bool in_hand = false;    // of somebody else, and open: it has no shapes, but …
        bool reachable = false;  // … for a hand that is near
        Opened told;             // and so it is shown,
        bool told_held = false;
        bool folds = false;      // or will be in a moment
        Thing moved = 0;         // by this one of its things, to there
        Pose at;
        int showing() const {
            int n = 0;
            for (const Member& m : members) n += m.shows;
            return n;
        }
    };

    /// An entity.
    struct Item {
        rep::Entity* entity = nullptr;
        EntityId id = rep::kNoEntity;
        Info info;

        // as the registry has it
        Place place;
        u64 identity = 0;               // of its content; 0: it has none of its own
        std::vector<EntityId> members;  // of its content
        Item* up = nullptr;             // the item that it is part of, if that is there
        std::vector<Item*> parts;       // those that are part of this one
        Stuck stuck;                    // in whom a blade of its group is
        PeerId hand = rep::kNoPeer;     // in whose it has been last

        // here it is seen as one of these three, or not at all
        Thing live = 0;                 // my own object
        Real* shown_by = nullptr;
        bool ghost_shown = false;

        Real* real = nullptr;           // made from its content
        std::unique_ptr<Picture> ghost;
        double ghost_idle = 0;          // since when the ghost is not needed
        bool ghost_old = false;         // the real one has been shown since, and can have changed
        bool handle = false;
        std::unique_ptr<Look> look;

        // where it is shown: the owner's track in some space, and what is left of the last jump
        rep::Track<Pose> track;
        Motion::Space space = Motion::Space::None;
        EntityId space_of = rep::kNoEntity;
        u8 space_part = 0;
        bool in_a_stranger = false;     // it sticks in somebody who does not stand here: its track says where that is in the world
        bool placed = false;            // `shown` means something
        Pose shown;                     // world
        float scale = 1;
        Pose beside;                    // of a part: relative to the one it is part of
        bool beside_known = false;
        bool jumped = false;            // the next pose can be somewhere else for a reason that nobody shall see
        Vec3 hung;                      // in a holster: how far it was moved to his clothes, in the space of the link of his body
        Vec3 off_p;                     // left of a jump, world
        Quat off_q;
        bool still = false;             // nothing to move until something new is heard
        Vec3 velocity;                  // of `shown`
        double velocity_at = 0;
        Vec3 velocity_from;

        // mine
        u64 saved_identity = 0;         // of the content that my object is, or was when it was written down
        u32 saved_mark = 0;
        u64 saved_shape = 0;            // which things were in the group
        double saved_at = 0;
        double differs_since = kNever;  // from its content
        double write_again = 0;         // the registry has not taken it
        double loose_since = kNever;    // out of my hands and slots, and nobody has been told
        double busy_until = 0;
        bool awake = true;
        bool stream_once = false;       // where it is has to be written although it does not move
        Motion sent;
        double next_glance = 0;
        double next_see = 0;

        // work
        bool dirty = true;
        double next_look = 0;
        bool bodiless = false;          // it hangs on or sticks in somebody who is not to be seen, dead, on his way or a stranger: then it is not either
        bool guarded = false;           // it hangs on somebody who is away, or comes out of a tube with him: nobody takes it from him
        Vec3 moved;                     // that far from `shown` it is drawn: it comes out of a tube
        const Measures* measures = nullptr;
        bool orphan = false;            // its owner has left and takes it with him
        bool stays = false;             // the session ends, and it stays on this machine, whoever has it for the others
        bool lost = false;              // somebody else has had it since my object of it was looked at last
        bool untouched = false;         // since I have heard of it, or since it was paid for, it was in no hand
        bool stood_known = false;       // and there it was then:
        Vec3 stood;
        PeerId lender = rep::kNoPeer;   // in the hub: he had it when I needed it for a moment, and no hand of mine has gripped it
        rep::Epoch since = 0;           // host: the operation by which it became somebody else's. 0: he has made it
        u8 hands = 0;                   // of mine, that a gift of it goes into, or that it was in until I gave it away
        double used_up = -kNever;       // since when nothing is to be seen of it any more
        double end_announced = -kNever;
        u32 job = 0;                    // it is being built
        double next_build = 0;
        int failures = 0;
        int breaks = 0;                 // how often what stood here has fallen apart by itself
        double claim_again = 0;         // by a mere touch
        double given_at = -1e9;         // back to its owner, and he has not said anything about it since
        double heard_at = -1e9;         // of it for the first time
        double opened_at = -1e9;        // before my player's eyes
        double shut_at = -1e9;
        bool on_its_way = false;        // I have just given it to a hand that has it already, and he has not said so yet: here it would stand in the bag that it has come out of
        Into into;                      // somebody has put it into this bag of mine, and there it belongs as soon as it is made, whatever has become of the bag by then
        Thing into_that = 0;            // my object of that bag
        u8 granted = 0;                 // it is mine by the answer to this wish, and in my hand already
    };

    /// On its way to the host.
    struct Claim {
        std::vector<EntityId> ids;
        struct Taken {
            EntityId leader;
            u64 identity;  // of what I have in my hand now
            bool mine;     // it was mine before, too
            u32 mark;      // at the end of the last frame
            bool changed = false;  // in this one
            u32 apart = 0;         // the same of what my player has taken off it since
        };
        std::vector<Taken> taken;
        struct Birth {
            Thing thing;
            EntityId from;    // the leader of what it has come out of, one of `taken`
            EntityId source;  // that itself, if the game has said it, else the leader
            Thing out_of;     // my object of it
        };
        std::vector<Birth> births;  // came out of these before the answer
        u32 round = 0;
        bool lost = false;          // one of them is somebody else's or has been since, so all of them will be refused

        const Birth* birth(Thing t) const {
            for (const Birth& b : births)
                if (b.thing == t) return &b;
            return nullptr;
        }
    };

    /// A hand that is closed around something that is not here.
    struct Reach {
        EntityId item = rep::kNoEntity;
        double since = 0;
        PeerId asked = rep::kNoPeer;
        bool by_handle = false;
        u32 copy_job = 0;
    };

    struct Job {
        u32 id = 0;
        EntityId item = rep::kNoEntity;
        u64 identity = 0;
        double since = 0;
        int copy_for = -1;  // the hand that gets a copy; -1: for the item itself
        u32 last = 0;       // frame
        Port::Strikes ahead = Port::Strikes::No;  // nobody needs it yet: he may strike with it
    };

    /// What a guest has on him when a world ends, and strikes with. He brings it into the next one, and comes there when my player sees again: so it is made
    /// before he is there, as long as that one sees nothing.
    struct Brought {
        PeerId who = rep::kNoPeer;
        u16 def = 0xFFFF;
        u64 identity = 0;
        int leads = 0;
        std::vector<u16> defs;    // of its parts, in the order of its content
        std::vector<u8> payload;
        u32 job = 0, last = 0;    // last: frame
        Real* real = nullptr;     // it stands here
    };
    std::vector<Brought> brought_;
    double comes_until_ = 0;

    struct Asked {
        EntityId item;
        PeerId who;
        u8 hand;
        double since;
        bool gift = false;  // he does not know its entity, so he cannot claim it
    };

    /// My player has taken something out of a bag that a friend holds open. That one is his, and only he knows what is in it, so he is asked for this one thing. Until he answers my player has it in his
    /// hand, and nobody hears of it.
    struct Wish {
        u8 number = 0;
        EntityId bag = rep::kNoEntity;
        Thing out_of = 0;           // my object of it
        std::vector<Thing> things;  // that he has not granted yet
        std::vector<Thing> all;
        u64 told = 0;               // the last content of the bag that names them
        u8 hand = 0;
        PeerId asked = rep::kNoPeer;
        double since = 0;
    };

    /// The other side of that.
    struct Pull {
        EntityId bag;
        PeerId who;
        OutArgs what;
        double at;  // host time, when he has asked
    };

    /// Of the host, for somebody's hand, but it is not an item yet.
    struct Gift {
        Thing thing;
        PeerId to;
        u8 hand;
        double since;
    };

    /// What is still seen of an item that has ended: its picture or its object.
    struct Remains {
        EntityId id;
        std::unique_ptr<Picture> ghost;
        Thing thing;
        Pose at;
        double until;
    };

    struct First {
        std::vector<Thing> things;
        std::function<void(bool)> then;
        double since;
        bool claimed = false;
    };

    /// Where an item was seen when it ended, or a thing that has gone out of my player's hand: one of its kind that comes into a bag now comes from there.
    struct Passed {
        Went what;
        double when = -1e9;
    };

    /// A bag of my player's that was open a moment ago and that nobody else knows of any more: he has put it on, or away.
    struct PutOn {
        EntityId id = rep::kNoEntity;
        Thing bag = 0;
        double when = -1e9;
    };

    struct AtEnemy {
        EntityId enemy;
        Place::Kind kind;
        u8 at;
        Pose pose;
    };

    /// Lists of things that keep their memory.
    class Lists {
    public:
        class Use {
        public:
            explicit Use(Lists& of) : of_(of) {
                if (of_.spare_.empty()) of_.spare_.push_back(std::make_unique<std::vector<Thing>>());
                list_ = std::move(of_.spare_.back());
                of_.spare_.pop_back();
                list_->clear();
            }
            ~Use() { of_.spare_.push_back(std::move(list_)); }
            Use(const Use&) = delete;
            Use& operator=(const Use&) = delete;
            std::vector<Thing>& operator*() const { return *list_; }
            std::vector<Thing>* operator->() const { return list_.get(); }

        private:
            Lists& of_;
            std::unique_ptr<std::vector<Thing>> list_;
        };

    private:
        std::vector<std::unique_ptr<std::vector<Thing>>> spare_;
    };

    // ---- core.cpp
    /// On a guest's machine: his level has made it for itself, and it is about to go.
    bool own_copy(const Known& k) const { return registry_ && self_ != rep::kHost && !own_scene_ && k.origin == Origin::World && !k.item && !k.real; }
    bool in_world() const { return registry_ && registry_->in_world(); }
    bool owned(const Item& i) const { return (last_word_ ? i.entity->told_owner() : i.entity->owner) == self_; }
    /// Mine, unless the host says no.
    static bool open(const Item& i) { return i.entity->claiming; }
    /// Its owner has said where it is. After a change of owner that takes a moment.
    static bool said(const Item& i) {
        return i.place.kind != Place::Kind::Nowhere && (i.place.who == rep::kNoPeer || i.place.who == i.entity->owner);
    }
    /// It is about to end, and what stood for it here is gone already.
    bool is_used_up(const Item& i) const { return now_ - i.used_up <= tune_.end_announced; }
    Item* find(EntityId) const;
    /// The item that a thing stands for, mine or not.
    Item* item_of(const Known&) const;
    Known* known(Thing);
    const Known* known(Thing) const;
    Known& learn(Thing, u16 def, Origin, u64 key);
    void group_of(Thing, std::vector<Thing>& out);
    /// The one that says where its whole group is.
    static Item& leader(Item&);
    static const Item& leader(const Item& i) { return leader(const_cast<Item&>(i)); }
    template <class F>
    static void each_member(Item& leading, F&& f) {
        f(leading);
        for (size_t i = 0; i < leading.parts.size(); i++) {
            Item* p = leading.parts[i];
            f(*p);
            // One level is what is written. While two groups become one there can be a second for a moment.
            for (size_t j = 0; j < p->parts.size(); j++)
                if (p->parts[j] != &leading) f(*p->parts[j]);
        }
    }
    Item& add(rep::Entity&);
    void remove(Item&);
    void read_place(Item&);
    void read_content(Item&);
    void read_cut(Item&);
    void read_motion(Item&, bool fresh);
    void led_by_a_hand(const Item& leader, EntityId enemy);
    bool in_a_stranger(Motion::Space, EntityId of);
    /// It sticks in somebody whom only its owner has, so nothing of it is here, and nobody can be struck with it: what it does over there he tells.
    bool nowhere_here(const Item& l) const { return l.in_a_stranger && !COOP_MUT("it_strikes_out_of_a_stranger"); }
    /// It sticks in the body of somebody.
    bool in_a_body(const Item& l) const { return l.space == Motion::Space::Person || (l.space == Motion::Space::Thing && !find(l.space_of)); }
    void link(Item&);
    void unlink(Item&);
    void look_again(Item&);
    /// Everybody can claim it. If it is mine it must never be said to be in my hands without a claim that settles who was
    /// first: until that is answered somebody else can have it, whatever is written.
    static bool up_for_grabs(const Item& leading) {
        return said(leading) && (leading.place.kind == Place::Kind::Free || leading.place.kind == Place::Kind::Slot);
    }
    static bool locked_for(const Item& leading, PeerId who);
    bool can_take(const Item& leading, Why) const;
    bool contested(const Item& leading) const;
    /// Goods that nobody has paid for, and the store of which sells here.
    bool sells(const Item& leading) const { return leading.place.unpaid && (sells_ >> (leading.place.unpaid - 1) & 1); }
    /// For the others it counts as goods still, but my player has just paid for it.
    bool paid_here(const Item& leading) const;
    void look_at_the_stores();
    void take_goods_back();
    void give_back(Item& leading);
    void give_all_goods_back();
    bool somebodys_own(const Item& leading);
    /// What stands here for this group is what its content says, and it is seen.
    bool stands_as_said(const Item& leading);
    bool gone_already(Thing t) { return port_.where(t).in == Spot::In::Gone; }
    bool claim(std::span<Item* const> leaders, Why);
    void take_answers();
    void finish(Claim&, bool ours);
    void set(Item&, const Place*, const Content*);
    void set_place(Item&, const Place&);
    void end(Item&);
    void forget_thing(Thing);
    void remove_thing(Thing);
    void find_what_slipped_out(Thing bag, std::vector<Thing>& out);
    void remove_real(Real*);
    void stay_here(Item& leading, bool make);
    void go_by_his_last_word();
    /// Which of that my player has on him.
    std::vector<EntityId> part_with_what_is_outdated();
    void take_what_is_mine(const std::vector<EntityId>& was_on_me);
    std::vector<Thing> make_mine(Item& leading);
    void take_along(Item& leading, u8 hands);
    void come_along(Thing, u8 hands);
    void keep_it_with_him();
    void take_apart(std::vector<Thing>& stay);
    void leave_behind(bool alone);
    void forget_entities();
    bool certain(const Item&) const;
    void decide_firsts();
    const AtEnemy* enemy_with(const std::vector<Thing>& group) const;
    void leave_remains(Item&);
    void clear_away(Remains);
    void clear_remains(EntityId);

    // ---- watch.cpp
    Place in_my_hands(const Item& leading, u8 hands) const;
    void take_births();
    void doubt_births();
    void goes_in_doubt(Thing, bool refused);
    void ask_for_source(const Known& born);
    void inherit_doubt(Known& child, Thing from);
    void inherit_doubt(Known& child, const Known& from);
    void read_hands();
    u8 hands_with(const std::vector<Thing>& group) const;
    void lead_as_before(std::vector<Thing>& group);
    void hold_back_leftovers();
    void forget_what_is_gone();
    void reach_out();
    void stop_reaching(int hand, bool let_go);
    void answer_questions();
    /// Into this hand of his, out of these of mine. `wish`: he has it already. `into`: not into a hand, but into his bag.
    bool pass_on(Item&, PeerId to, u8 hand, u8 out_of, u8 wish = 0, const Into& into = {});
    bool lay_into(const std::vector<Thing>& group, Thing bag);
    void see_where_it_goes(Item&, const Into&);
    Item* bag_for(const Item&, Thing& mine);
    bool put_into_my_bag(Item&);
    void hand_out();
    bool hand_out(const Pull&, Item& bag);
    bool ask_for_it(const std::vector<Thing>& group, const Item& bag);
    void look_at_the_wishes();
    void give_up(Wish);
    bool granted(Item& leading, u8 number);
    bool asked_out_of(Thing bag) const;
    void pass_on_gifts();
    void see(Thing any);
    bool others_are_here() const;
    bool meet_the_players(const std::vector<Thing>& group, bool held, bool by_turns = true);
    void let_pass(Known&, Known::Meets);
    void gone(Thing);
    bool remove_own_copies(const std::vector<Thing>& group);
    bool take_in(const std::vector<Thing>& group, u8 hands);
    void refuse(const std::vector<Thing>& group, u8 hands);
    bool come_out(const std::vector<Thing>& group, const Spot&);
    void tell_the_bag(const std::vector<Thing>& group);
    void put_away(const std::vector<Thing>& group, const Spot&);
    bool locked_to_me(Thing);
    bool must_not_go_with_me(Thing);
    bool keep_what_is_in(const std::vector<Thing>& bag);
    template <class F>
    void each_new_inside(const std::vector<Thing>& bag, F&& f);
    bool undecided_inside(const std::vector<Thing>& bag);
    bool undecided_inside(const std::vector<Thing>& bag, std::vector<Thing>& asked);
    Item* came_out_of(const Known&);
    void take_out_new(const std::vector<Thing>& bag);
    Thing outermost(Thing box);
    // ---- what my player has out of a pack that not everybody has: Port::only_here()
    bool only_here(Thing t) { return port_.more_here() && port_.only_here(t); }
    /// Nobody else can ever have had it: it did not only come to hang on something of that kind.
    bool his_alone(Thing t) { return port_.more_here() && port_.strange(t); }
    bool leave_out_what_is_only_here(std::vector<Thing>& group, const Spot&, bool lies);
    bool in_what_is_only_here(Thing box);
    std::vector<Thing> leave_it_here(const std::vector<Thing>& bags);
    void show_what_enemies_have(const std::vector<Thing>& group, bool his);
    void let_it_go(bool ends = false);
    void lose_what_it_is_caught_on();
    bool his_own_in(Hand);
    void take_his_own_along();
    /// Something of his that hangs on what somebody else has got, because the game has not let the two apart. Out of a bag both have come: what does not stay goes when they are.
    struct Caught {
        Thing thing = 0;
        bool goes = false;
    };
    std::vector<Caught> caught_;
    std::vector<Thing> leaves_with_;  // what was on him when he began to leave
    bool caught(Thing t) const { return std::any_of(caught_.begin(), caught_.end(), [&](const Caught& c) { return c.thing == t; }); }
    bool announce(const std::vector<Thing>& group, const Place&, bool urgent);
    double content_due(Item& leading, const std::vector<Thing>& group, bool firm);
    bool save(Item& leading, Content& out, bool alone = false);
    void bring_up_to_date(Item&);
    void write_motion(Item&);
    void write_look(Item&, bool tick);

    // ---- show.cpp
    void consider(Item& leading);
    void keep_what_is_joined(Item& leading);
    void present(Item& leading);
    void hide_goods(Item& leading);
    bool left_on_a_shelf_unseen(const Item& leading) const;
    bool shut(const Item& leading) const;
    bool stands_open(const Item& leading) const;
    void show_open(Item& leading);
    void straighten(Item& leading);
    void hold(Real&, bool in_hand, bool reachable);
    void say_open(Place&, const std::vector<Thing>& group) const;
    void shut_real(Real&, bool on);
    void lose(Item& leading);
    void enliven(Item& leading);
    void take_over(Item& leading, Vec3 velocity, bool by_itself = false);
    void renew(Item& leading);
    void take_back(Thing born);
    void take_off(const std::vector<Thing>& all);
    bool fits(const Item& leading) const;
    void show_ghost(Item&);
    void show_real(Item&, Real&);
    void show_nothing(Item&);
    void hide_member(Item&);
    void refresh(Real&);
    void make_ghost(Item&);
    void set_handle(Item&, bool on);
    void move_handle(const Item&);
    void tidy(Item&);
    void sweep();
    bool whole(const Real&);
    bool check_objects(Item& leading);
    bool check_real(Item& leading, Real&);
    void spoil(Real&);
    void place(Item& leading, float dt);
    Pose playing(Item&);
    bool settled(const Item&) const;
    bool target(Item&, Pose& out, float& scale);
    Vec3 from_the_pocket_to_his_clothes(Item&, const Pose& at);
    void set_down(Item&, const Pose&);
    void find_a_place(Item&);
    void move_real(Real&);

    // ---- led.cpp
    static Thing thing_of(const Real&, EntityId);
    bool is_loose(const Item&);
    Real* copy_of(Item& leading, bool whole = false);
    static Real* led(const Item& leading);
    void stands_for(Item& leading, Real&);
    void wake_up(Real&, Thing by, const Pose& at);
    void back_on_rails(Real&);
    bool keep_in_him(Item& leading);
    void exchange(Item& leading, Real& old);
    void want_ahead(Item& leading);
    void note_what_they_bring();
    bool make_what_they_bring();
    bool he_has_brought(Item& leading);
    void nobody_brings_anything();
    bool strikes_still(Item& leading);
    void tell_cut(Item& leading, const Port::Cut&);
    void stick_in(Item& leading, Thing);
    void stick_in_each_other(Item& leading);
    /// Adds those that a blade holds together with these, of the same owner and within reach like them. What has a blade in another one comes behind that.
    void with_what_is_on_the_blade(std::vector<Item*>& leaders);
    bool stays_his(const Item&);
    /// Mine, what a blade holds together with this that is mine, too, and lies in no hand of mine.
    std::vector<Item*> on_the_blade_of(const Item& leading);

    // ---- show.cpp once more
    void follow_bodies();
    void hold_on_rails();
    void want_real(Item& leading);
    void bind(Item& leading);
    void order_copy(Item& leading, int hand);
    BuildOrder order_for(const Item& leading, Content&) const;
    Progress change(Item& leading, u32 job, const BuildOrder&);
    void has_passed(u16 def, const Pose&);
    void make_at_once(Item& leading);
    Real& make_real(Item& leading, const std::vector<Thing>& things, const std::vector<EntityId>& ids, u64 identity);
    void forget_job(u32 job, bool cancel);
    float urgency_of(const Job&) const;

    Port& port_;
    Tuning tune_;
    Troubles troubles_;
    rep::Replicator* registry_ = nullptr;
    PeerId self_ = rep::kNoPeer;
    bool stands_ = false;   // the scene of the open world
    bool waiting_ = true;   // something in the open has not been announced yet
    bool own_scene_ = false;  // what this scene has put out is no copy of anything the host has, and my player can have taken it
    bool parting_ = false;  // my player leaves the session
    bool over_ = false;     // the session ends in this moment
    bool last_word_ = false;  // … or the world: what I have asked of the host and have not heard back about counts no more
    double parting_since_ = 0;
    double alone_since_ = 0;
    bool black_ = false;
    double now_ = 0;
    double last_update_ = 0;
    u32 frame_ = 1;
    u32 round_ = 1;  // what is asked in one of them goes out together

    std::vector<std::pair<EntityId, rep::Epoch>> had_;  // mine when this feature was switched off: what stood for them stands here still
    std::vector<std::unique_ptr<Item>> items_;
    std::unordered_map<EntityId, Item*> by_id_;
    std::vector<Item*> rootless_;  // parts of something that is not there
    std::vector<std::unique_ptr<Real>> reals_;
    bool untidy_ = false;  // some of them show nothing any more
    std::vector<Quick> quick_;
    bool some_ended_ = false;  // items_ has changed while somebody was walking over it
    std::unordered_map<Thing, Known> known_;
    std::unordered_map<Thing, AtEnemy> at_enemy_;
    std::vector<Claim> claims_;
    std::vector<First> firsts_;
    std::vector<Asked> asked_;
    std::vector<std::pair<Thing, u8>> along_;  // while a world ends: these have to be on my player when his scene goes, if possible in these hands
    std::vector<Thing> with_him_;              // … and until it goes: there they are now
    std::vector<Gift> gifts_;
    std::vector<Wish> wishes_;
    std::vector<Pull> pulls_;
    std::vector<Thing> laid_;  // Known::laid
    u8 last_wish_ = 0;
    std::vector<Remains> remains_;
    /// In whose hand things have been last that have ended a moment ago: the word of an explosion comes after the end of the grenade.
    struct HadIt {
        EntityId item = rep::kNoEntity;
        PeerId who = rep::kNoPeer;
        double ended = -kNever;
    };
    HadIt had_it_[32];
    int next_had_it_ = 0;
    Passed passed_[8];
    int next_passed_ = 0;
    PutOn put_on_[4];
    int next_put_on_ = 0;
    std::vector<Job> jobs_;
    u32 last_job_ = 0;
    Reach reach_[2];
    std::vector<Thing> held_[2];
    std::vector<Thing> slots_;
    InHand in_hand_[2];
    int clearing_ = 0;  // so many more times what update() does not find has been cleared away
    bool only_mine_ = false;  // the game clears up here for a guest
    double next_look_alone_ = 0;
    u8 sells_ = 0;  // which stores do here; a bit for each
    int announced_now_ = 0;
    int passes_now_ = 0;

    Lists lists_;
    std::vector<Thing> turn_;
    std::vector<Born> born_;
    struct GoneInDoubt {
        Known it;
        bool refused;
    };
    std::vector<GoneInDoubt> gone_in_doubt_;  // in this frame: something new can have come out of them
    std::vector<u8> place_bytes_, content_bytes_, motion_bytes_, info_bytes_, args_bytes_;
    Saved saved_;
    Content content_;
};

/// f(Known&) for everything in the bags of this group that the others do not know to be in there.
template <class F>
void Core::each_new_inside(const std::vector<Thing>& bag, F&& f) {
    if (bag.empty()) return;
    Lists::Use all(lists_);
    port_.stored_in(bag.front(), *all);
    for (Thing t : *all) {
        Known* k = known(t);
        if (k && !k->real && !k->leftover && k->new_in(port_.where(t).inside)) f(*k);
    }
}

}  // namespace coop::items
