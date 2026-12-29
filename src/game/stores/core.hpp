// Which stores of the hub sell the host's goods to everybody, and what each machine does for that. A box that a store sells is an item like any other, with one word more (items/fields.hpp).
// Here is only what the stores themselves have to do: say which are common, hold back a guest's own goods while they are and bring them out again afterwards, keep the game's list of what is for
// sale right, and let nobody's save say anything that is not so (docs/WORLD.md, 7).
#pragma once

#include <set>
#include <vector>

#include "base/mutation.hpp"
#include "game/stores/port.hpp"
#include "game/stores/stores.hpp"
#include "rep/replicator.hpp"

namespace coop::stores {

struct Moment {
    double now = 0;            // monotonic seconds
    bool black = false;        // my player sees nothing
    bool built = false;        // everything that the scene makes by itself is there
    rep::WorldId here = 0;     // the world that this scene belongs to
    bool in_world = false;     // and the registry can be read and written
    bool items = false;        // the feature of the items works here
    bool coming_back = false;  // the host was lost, and the mod tries to get back to him
};

class Core {
public:
    explicit Core(Port& port) : port_(port) {}

    // ---- life
    void session_started(rep::Replicator&, bool host);
    /// `goes_on`: only this feature stops here, and the others play on.
    void session_ended(bool goes_on);
    void world_opened();
    /// `stands`: it does not leave, only this feature stops here. Then no later frame comes for it.
    void scene_leaving(bool stands);
    void state_changed(const rep::Entity&);
    void resynced() { news_ = true; }
    /// Before that of the items.
    void update(const Moment&);
    /// A piece of work is waiting, and so it is done. True: nothing is left.
    bool fills() const;
    bool work();
    /// Nothing of my player's own is still to be put back.
    bool at_rest() const;

    // ---- asked by hooks
    /// The game is about to open this store. True: it does not.
    bool hold_back(int store, bool guest);
    /// … and to write down what it has for sale.
    bool may_save(int store);

    // ---- stores.hpp
    bool common(int store) const { return in(store) && (host_ ? bits_ >> (store - 1) & 1 : is_[store] == Is::Common); }
    bool shut(int store) const { return in(store) && is_[store] == Is::Shut; }

    /// For the log and the tests.
    enum class Is : u8 {
        Unknown,
        Shut,     // my player has not found the merchant: the game has switched it off
        Held,     // the game was about to open it, and nothing has happened yet
        Common,   // a guest's: it sells the host's goods. Its own are in his save, and stay there
        Empty,    // the same store a moment later: it has nothing for sale
        Filling,  // his own goods come
        Half,     // … but not all of them could be made. What he has in his save is whole, and stays so
        Own,      // everything is as alone. The host's are all like that
    };
    Is is(int store) const { return in(store) ? is_[store] : Is::Unknown; }
    static const char* name_of(Is);

private:
    static bool in(int store) { return store >= 1 && store <= kMost; }
    void set(int store, Is now);
    void find_out(const Moment&);
    void decide(const Moment&);
    void take_back();
    void say();
    void read();
    bool look(int store, const Moment&);
    void empty(int store);
    void fill_at_once(int store);
    void finish_what_is_begun();
    void opened(int store);
    void look_at_the_books();
    void make_lists(const Moment&);

    Port& port_;
    rep::Replicator* registry_ = nullptr;
    bool host_ = false;
    int count_ = 0;
    Is is_[kMost + 1] = {};
    double since_[kMost + 1] = {};
    int step_[kMost + 1] = {};
    bool by_us_[kMost + 1] = {};     // the game's own Start() has never run
    bool mourned_[kMost + 1] = {};
    bool unsaved_[kMost + 1] = {};   // the game wanted to write it down, and it was not the time for that
    bool held_lately_ = false;       // since the last update(): that belongs to the scene that comes

    rep::WorldId decided_ = 0;       // host: for this world
    u8 bits_ = 0;                    // host: his. Guest: what he has heard
    bool told_ = false;              // guest: he has heard it
    bool news_ = false;
    double in_since_ = -1;           // guest: in this world

    u64 version_ = 0;
    int list_again_ = 0;             // frames: the items have to have done their part first
    bool items_ = false;             // at the last look
    bool whole_[kMost + 1] = {};     // there is an object for everything that it has for sale
    std::set<rep::EntityId> on_sale_[kMost + 1];
    bool owed_[kMost + 1] = {};      // something is sold, and the save does not know it
    std::vector<Good> goods_;
    std::vector<u32> things_;
};

/// What a scanner may do with the goods of a common store. It reads what my player brings, as alone. What lies in the beam already when it becomes his, or has come to him without his doing and falls
/// there out of the hand of a friend who is gone, he has not brought: that has to come out of the beam first. This outlives the session and the feature, for the box goes on lying there.
class Tills {
public:
    struct Box {
        u32 thing = 0;
        bool there = false;  // it exists and is switched on
        bool mine = false;
    };
    enum class Answer : u8 { No, AsTheGame };
    /// The counter asks whether it reads the code of this box.
    Answer counter_reads(const Box& box) const {
        if (!box.there || (!box.mine && !COOP_MUT("parked_boxes_are_scanned"))) return Answer::No;
        return noted(box.thing) && !COOP_MUT("who_passes_by_pays") ? Answer::No : Answer::AsTheGame;
    }

    /// It has become my player's in this moment. `by_itself`: he has done nothing for that.
    void comes(u32 thing, bool by_itself, double now);
    bool noted(u32 thing) const;
    bool empty() const { return notes_.empty(); }

    struct Look {
        bool gone = false;         // or paid for: it is no business of a counter any more
        bool held = false;         // my player has it in his hand
        bool lies = false;         // nothing moves it
        bool in_the_beam = false;  // its code is where a counter reads it
    };
    /// Once a frame, and whenever the counter asks for one of them: Look(thing).
    template <class F>
    void update(double now, F&& look) {
        std::erase_if(notes_, [&](Note& note) { return !stays(note, look(note.thing), now); });
    }
    void clear() { notes_.clear(); }

    /// The end of a scan is due. Pays: the game goes on. Waits: it is asked again in the next frame. Fails: nobody pays.
    enum class End : u8 { Pays, Waits, Fails };
    /// `secure`: asks for the box, and says whether nobody can get it any more. `waited`: seconds, since it was due.
    template <class F>
    static End end_of_scan(bool there, bool paid, double waited, F&& secure) {
        if (!there || paid) return End::Fails;
        if (secure() || COOP_MUT("paid_before_it_is_his")) return End::Pays;
        return waited < kPatience ? End::Waits : End::Fails;
    }

private:
    struct Note {
        u32 thing;
        bool falls;              // it is still on its way out of somebody else's hand, wherever it is
        double since;
        double lies_since = -1;
    };
    static bool stays(Note&, const Look&, double now);

    static constexpr double kJustMine = 0.3;  // seconds: so long a hand needs to close around it
    static constexpr double kLies = 0.5;      // so long nothing has moved it: then it has fallen. In the moment in which it is let go it does not move either
    static constexpr double kPatience = 1.5;
    std::vector<Note> notes_;
};

}  // namespace coop::stores
