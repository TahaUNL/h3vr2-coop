// The state of one item as its own scripts have it: what the game's save format forgets, whether anything about it has
// changed, whether it still moves by itself, and whether it may go off on this machine.
#pragma once

#include <memory>
#include <span>
#include <vector>

#include "game/items/payload.hpp"
#include "rep/types.hpp"

namespace game {
struct Bag;
struct GameObject;
struct ItemDef;
struct RoundData;
struct RoundHolder;
}  // namespace game

namespace coop::items {

struct Opened;

/// All that others would notice about an item, as numbers.
class Reading {
public:
    /// `named`: what follows a part() can be told apart later, for the log.
    void clear(bool named = false) { trembles_.clear(), hangs_.clear(), parts_.clear(), firm_ = 0, named_ = named, only_here_ = false; }
    void part(const char* name) {
        if (named_) parts_.push_back({name, trembles_.size(), firm_});
    }
    /// From 0 to 1, as almost everything that moves on a gun. It trembles, so a difference below 1/200 is none.
    void position(float v) { trembles_.push_back(v); }
    void degrees(float v) { trembles_.push_back(v / 100); }
    /// From 0 to 1, of what the physics or a script moves without anybody doing something: a barrel that hangs down, a crane, a
    /// lid. It is for Hanging and makes no difference here.
    void loose(float v) { hangs_.push_back(v); }
    const std::vector<float>& hangs() const { return hangs_; }
    void exact(u64 v);
    void exact(const void* object) { exact(u64(reinterpret_cast<uintptr_t>(object))); }
    void round(::game::RoundData*);
    void rounds(::game::RoundHolder*);
    /// What is in a box out of a store.
    void contents(::game::ItemDef*);
    /// One of the rounds, or what is in the box, is out of a pack that the others need not have.
    bool only_here() const { return only_here_; }

    /// Keeps the first of all values that only tremble, so nothing that lies still can go back and forth between two.
    /// True when this one is another one than what was kept. `where`: the part that makes the difference, if both are named.
    bool replaces(Reading& kept, const char** where = nullptr) const;

private:
    /// Less than 1: the same.
    double distance(const Reading&) const;
    struct Part {
        const char* name;
        size_t first;  // of its values that tremble
        u64 firm;      // up to here
    };
    const char* first_difference(const Reading&) const;

    std::vector<float> trembles_, hangs_;
    std::vector<Part> parts_;
    u64 firm_ = 0;
    bool named_ = false, only_here_ = false;
};

/// What hangs on an item of mine and swings is told when it has come to rest, and only if that is somewhere else than where
/// the others have it.
class Hanging {
public:
    /// `at`: as it is now.
    bool news(const std::vector<float>& at, double now);
    /// It is being written down: from then on the others have it as it is at the next question.
    void told() { told_.clear(); }
    /// It was elsewhere at the last question, and has not been told. Whoever asks only now and then never hears that it rests there: he can find it in
    /// the same place by chance while it swings to and fro.
    bool elsewhere() const { return elsewhere_; }

private:
    std::vector<float> told_, here_;
    double since_ = 0, asked_ = 0;
    bool elsewhere_ = false;
};

/// The scripts of one item that have such state. Looked up once; what is attached to the item or stored in it is not its own.
class Works {
public:
    /// `barrel`: of a gun that breaks open, or null.
    explicit Works(::game::GameObject* root, ::game::GameObject* barrel = nullptr);
    ~Works();
    Works(const Works&) = delete;
    Works& operator=(const Works&) = delete;

    /// Appends what the save format forgets. `now`: host time, for what burns.
    void read(u8 part, double now, std::vector<Extra>& out) const;
    /// All that was read of this part, into an object that has just been made: in the same call, before its first Start().
    void write(std::span<const Extra>);
    /// What the game's own restore has only set going is brought to its end. `to_come`: what write() will be given then.
    void settle(std::span<const Extra> to_come);
    /// What can be written only after the first Start(). Once per frame, until there is nothing left.
    bool finish(double now);

    void look(Reading&, double now) const;
    bool at_rest() const;
    /// A burning grenade goes on here, or it waits for whoever it belongs to. What does something by itself when my player
    /// is near or far does not do it either while it is somebody else's.
    void arm(bool mine, double now);
    /// A bag that its owner has fixed in the air, here or on his machine.
    bool hangs() const;
    /// Null: it is none.
    ::game::Bag* bag() const;
    /// Of a bag. False: it is none.
    bool opened(Opened&) const;
    /// Of a bag that somebody else has: so it is in his hand, and what it weighs is to be seen as for him. `at_once`: it has been so for a while.
    void show_open(const Opened&, bool held, bool at_once);
    void in_no_hand();
    bool folds() const;
    /// Once per frame while it does. False: it has got there.
    bool fold(float dt);
    /// What its content says, for a bag that is changed and not made anew. `held`: then whether it is open is for show_open() to say.
    void bag_is(bool open, bool hangs, bool held);
    /// So it was said last: it belongs to somebody else.
    bool foreign() const;
    /// Of a grenade that burns, or will as soon as no hand holds it: whose explosion that is. kNoPeer: of nothing like that.
    rep::PeerId thrown_by() const;

private:
    struct Found;
    std::unique_ptr<Found> found_;
};

}  // namespace coop::items
