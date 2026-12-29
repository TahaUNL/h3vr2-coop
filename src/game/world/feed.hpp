// What a player puts into his own machines. Cash machine, recycler, stash and stores run on every machine for
// its own player, but the things that lie around are the same for all: a coin that a friend has thrown
// would be paid out on every machine that sees it fly by. The same goes for whatever in a level reacts to
// things that touch it: slots, sockets, buttons, beams. A thing works on the machine of its owner only.
//
// - What falls into a machine counts for the player it belongs to: whoever threw it.
// - What a button destroys is claimed first. All of it is ours, or nothing happens.
#pragma once

#include <span>
#include <vector>

#include "base/types.hpp"

namespace coop::world {

/// What a thing is to this machine, as the items feature knows it.
enum class Whose : u8 {
    Mine,
    Private,  // has no entity: only this machine knows it (from my stash, on a shelf of my store)
    Others,   // somebody else's, also when it lies around: it belongs to who touched it last
};

/// May a machine of my player take this in, because it fell into it? The same for the coin slot, the stash,
/// the scanners of the stores, card slots and sockets.
inline bool may_take(Whose w) { return w != Whose::Others; }

/// A button with a body of its own counts as pressed when it is pushed far enough, whatever does that. Asked
/// when it is about to. `touching`: whose the things are that touch it; the picture of an enemy that another
/// machine moves belongs to Others. None: the game moves it by itself.
bool may_press(std::span<const Whose> touching);

/// The recycler: a button destroys everything in the chute and pays for it.
class Recycler {
public:
    using Item = u64;  // the glue's number of a thing

    class Port {
    public:
        /// What is in the chute now and is not ours yet.
        virtual void foreign(std::vector<Item>& out) = 0;
        /// Claims all of them or none; answered() follows, at once or later.
        virtual void claim(const std::vector<Item>&, u32 ticket) = 0;
        /// The game's own function: everything goes, my player is paid.
        virtual void run() = 0;
        /// Nothing comes of it.
        virtual void refuse() = 0;

    protected:
        ~Port() = default;
    };

    explicit Recycler(Port& port) : port_(port) {}

    /// My player has pressed the button.
    void pressed(double now);
    void answered(u32 ticket, bool granted);
    void update(double now);
    /// The scene or the session has ended.
    void forget() { waiting_ = 0; }
    bool busy() const { return waiting_ != 0; }

private:
    void go_on();

    Port& port_;
    u32 ticket_ = 0, waiting_ = 0;
    int rounds_ = 0;
    double now_ = 0, since_ = 0;
    std::vector<Item> items_;
};

}  // namespace coop::world
