// The things of a level: what each class says and how it is changed, with the game's own functions. One line per class in
// the tables of docs/WORLD.md, section 8.
#pragma once

#include <vector>

#include "game/world/glue/common.hpp"
#include "game/world/port.hpp"

namespace game {
struct Component;
struct GameObject;
struct UnityObject;
}  // namespace game

namespace coop::world::glue {

struct Thing {
    Class cls = Class::None;
    il2::Handle<::game::Component> it;         // of its class
    il2::Handle<::game::UnityObject> more;     // fuse box: the fuse. Crate: the lid
    Vec3 at;                                   // where it was when the level was looked at
    il2::Handle<::game::Component> item;       // what sits in it at the start, wherever it is by now: a script of a fuse, a coil or a chip
    Key key = 0;                               // the name of that one: items::keyed
    Values last{};
    bool broken = false;                       // it could not be read: it stays as it was. Terminal: its screen has failed
    bool still = false, borrowed = false;      // what was switched off, and how it was before
    // Sockets: what was found in them last, so that the items feature is not asked in every frame.
    const void* seen = nullptr;
    il2::Handle<::game::GameObject> sits;
    bool others = false;  // and it was somebody else's: what becomes of it is not my player's doing
};

/// A thing of the level while this feature is off or asleep. The game keeps the object for as long as the scene stands; when that goes nobody
/// says so to a feature that is off, so nothing here may hold on to it.
struct Remembered {
    Class cls;
    il2::WeakHandle<::game::Component> it;
    il2::WeakHandle<::game::UnityObject> more;
    Vec3 at;
    il2::WeakHandle<::game::Component> item;
    Key key;
    Values last;
    bool others;
};

class Things {
public:
    explicit Things(Parts& parts) : parts_(parts) {}

    std::vector<Thing>& all() { return things_; }
    Thing* get(int number) { return number >= 0 && size_t(number) < things_.size() ? &things_[size_t(number)] : nullptr; }
    void clear() { things_.clear(); }
    /// The first `n`: what stood in the level when it was looked at.
    std::vector<Remembered> remember(size_t n) const;
    void take_up(const std::vector<Remembered>& things);

    bool read(int number, Values& out);
    Applied apply(int number, int which, u64 value, const How& how);
    void hold_still(int number, bool still);

private:
    bool look(Thing& t, Values& out);
    Applied make(Thing& t, int which, u64 value, const How& how);
    u64 item_in(Thing& t, ::game::Component* item, u64 before);
    ::game::GameObject* object_for(const Thing& t, u64 value);

    Applied door(Thing& t, int which, bool value, bool instantly);
    Applied fuse_box(Thing& t, const How& how);
    Applied cube(Thing& t, bool instantly);
    Applied bar(Thing& t, bool instantly);
    Applied plug(Thing& t, u64 value);
    Applied chip(Thing& t, int which, u64 value);
    Applied target(Thing& t, bool fallen);

    Parts& parts_;
    std::vector<Thing> things_;
};

}  // namespace coop::world::glue
