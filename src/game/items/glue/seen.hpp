// What my own player holds and what hangs on him, for his image in the mirror (each_seen_on, items.hpp). The game shows him the pockets of his belt
// and his vest where he reaches for them, about a line through his eyes; on his image they hang where his friends see them on him: on his clothes.
#pragma once

#include <array>
#include <functional>
#include <vector>

#include "game/items/glue/anatomy.hpp"
#include "game/items/glue/pockets.hpp"
#include "game/items/hanging.hpp"
#include "game/items/items.hpp"
#include "il2/guard.hpp"

namespace game {
struct Storable;
}

namespace coop::items {

class Holding;

class OnMe {
public:
    /// `errors`: of one place on him. What cannot be shown there is no reason to leave out the rest.
    OnMe(Feature& errors, Things& things, Holding& holding) : errors_(errors), things_(things), holding_(holding) {}

    /// Once per frame, after the bodies.
    void each(const std::function<void(const Seen&)>&);
    /// The scene has ended.
    void clear();

private:
    using See = std::function<void(const Seen&)>;

    /// One object of something that he holds or carries: an item, or the open barrel of one. Each has its own pictures, so they stay the same ones
    /// when something is joined to it, and between his hand and his holster.
    struct Object {
        il2::Handle<::game::GameObject> object;
        Pose beside;              // the root of the whole
    };
    struct Pocket {
        Circle circle;
        Gliding glide;
        il2::Handle<::game::Storable> stored;  // null: nothing is in it
        int pieces = 0;           // joined in there: a stack stays the same one for the game when one is taken out of it or put to it
        std::vector<Object> objects;
        std::vector<Hung> parts;  // `at`: beside its root, as large as they are
        bool measured = false;
        float waited = 0;         // seconds
        // To his clothes, in the space of the link, and for which place there it was worked out.
        Vec3 moved;
        bool known = false;
        Pose at;
        float scale = 1;
    };
    struct Worn {
        il2::Handle<::game::GameObject> copy;  // what the game puts on him
        std::vector<Pocket> pockets;
    };
    /// Where a slot is on his image, and from where the game has it to there.
    struct Slot {
        int slot = 0;
        Pose link, moves;
    };

    void hands(const See&);
    void worn(Worn&, int slot, const See&);
    void back(const See&);
    void show(Pocket&, const Slot&, ::game::Pocket* real, ::game::Pocket* shows, const Pose& shape, ::game::Material* paint, const See&);
    void take_in(Pocket&, ::game::Storable*);
    bool find(int slot, Slot& out);
    /// All objects of this thing. None of them hangs below another one: the game joins them side by side.
    void objects_of(Thing);

    Feature& errors_;
    Things& things_;
    Holding& holding_;
    std::array<Worn, 2> worn_;  // belt, vest
    Pocket back_;
    u64 last_ = 0;              // the frame in which it was asked last
    Assembly assembly_;
    std::vector<::game::Transform*> tops_;
    std::vector<Thing> held_;
    std::vector<Body*> group_;
    std::vector<Hung> hung_;
};

}  // namespace coop::items
