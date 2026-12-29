// Where things hang on another player. The game has made the places of its pockets for somebody who has no body: a belt
// is wider than the figure that the others see, the rifle of a vest is in the middle of its chest, and the one on the
// shoulder floats beside its head. On a friend all of that is moved until it touches his clothes. Only what is seen of him
// here moves, and the handle with it; his own pockets stay where he reaches for them.
#pragma once

#include <span>

#include "base/math.hpp"
#include "base/types.hpp"

namespace coop::items {

/// What the catalogue says about the size of an item.
struct Measures {
    Vec3 middle, half;  // the box around all that is seen of it, in the space of its root
    Vec3 hook;          // the point of it that is in the middle of the pocket it hangs in
};

/// One of the things that are joined there.
struct Hung {
    const Measures* measures = nullptr;  // null: not known yet, it counts for nothing
    Pose at;                             // its root, in the space of the link that it hangs on: y along the body, z forward
    float scale = 1;
};

/// How far all of them have to go, in the space of that link. The first one is what hangs in the pocket. `slot`: local::Worn or
/// kShoulder.
Vec3 to_his_clothes(std::span<const Hung>, int slot);
/// The same for what is drawn of a pocket in which nothing hangs, a box or a ball. A large one is partly inside of him: its middle is not further
/// off his clothes than with a usual thing in it.
Vec3 to_his_clothes(const Measures& drawn, const Pose& at, int slot);

/// Which of the game's three paints a pocket has.
enum class Paint : u8 { Plain, Copies, Locked };
/// `copies`: it makes a copy for whoever takes what is in it. `locked`: its wearer has locked something to it, which may be out of it at the
/// moment.
Paint paint(bool copies, bool locked);

/// What is drawn of a pocket, on its way: it goes along when something is put in that hangs further out, and back when it is taken, and
/// it grows for a hand, all in the time that the game takes for this.
class Gliding {
public:
    /// One frame. `to`: how far it is to be from the game's own place; the first time it is there at once. True: it has moved or grown.
    bool step(float dt, Vec3 to, bool near);
    Vec3 moved() const { return at_; }
    /// So many times its own size.
    float size() const { return grown(share_); }

    /// How large the game shows a pocket, 1 to 1.2, after a share of the time in which it grows.
    static float grown(float share);

private:
    Vec3 from_, to_, at_;
    float way_ = 1, share_ = 0;
    bool there_ = false;
};

}  // namespace coop::items
