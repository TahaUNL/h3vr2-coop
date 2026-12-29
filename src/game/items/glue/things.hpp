// The game's objects behind the numbers of the core. Both halves of the glue stand on this: the scribe (scribe.hpp), who
// writes things down and builds them, and everything that holds, stores and moves them.
#pragma once

#include <memory>
#include <optional>
#include <unordered_map>
#include <vector>

#include "game/content.hpp"
#include "game/items/port.hpp"
#include "il2/runtime.hpp"

namespace game {
struct CompoundRigidbody;
struct GameObject;
struct Interactable;
struct SerializableObjectRoot;
struct Storable;
struct Transform;
struct VirtualRigidbody;
}  // namespace game

namespace coop::items {

/// One item. What is looked up here stays the same for as long as the object lives. All of it is kept with handles: the
/// collector does not see this memory, and the address of a component that is gone could belong to another one.
struct Body {
    Thing number = 0;
    content::Index def = content::kNone;
    il2::Handle<::game::GameObject> object;          // the root of this one item, not of the compound that it is in
    il2::Handle<::game::Transform> transform;
    il2::Handle<::game::SerializableObjectRoot> root;  // never null: without one it is no item (loot containers belong to world)
    il2::Handle<::game::VirtualRigidbody> body;      // null: gloves, blocks to shoot at, steel targets that stand by themselves
    /// The barrel of a gun that breaks open. While it is open it stands at the top of the scene, tied to the gun by a joint
    /// that is gone as soon as one of them is switched off. It is no item, but what hangs on it belongs to the gun.
    il2::Handle<::game::VirtualRigidbody> barrel;
    il2::Handle<::game::Storable> storable;          // its own; a compound has another one, and that one is stored. Can be null
    il2::Handle<::game::Interactable> interactable;  // null: steel targets that stand by themselves
    bool going = false;                              // destroyed by the mod; the game needs until the end of the frame
    Born birth;                                      // as it was noted
    content::Index told = content::kNone;            // Port::tell_as_another()
    bool early = false;                              // it was there before the scene was finished, or before anybody looked
    bool settled = false;                            // it is in play, whatever it says of itself: my player has taken it, or release() was said of it
    bool stood = false;                              // it has been in the scene for a frame at least, and the game knows all about it
    std::optional<i32> drew;                         // when the world has named it, keyed(): the number that the game had drawn, 0 for none yet
};

class Things {
public:
    /// kNone: the table of the content is not there yet, or does not have it.
    /// Two things of the game say that they are another one, the nanite knife a club and the trucker hat with a print the white one: whatever is made from what is written about them, by a save or for a friend, was that one.
    /// They are called by the name of that from which they were made.
    static void name_after(::game::GameObject*, ::game::ItemDef*);
    /// Something is or was here that the games of the others need not know. False for nearly everybody.
    bool more() const { return nameless_ || content::more_than_the_game(); }
    /// No other machine could build it as it is: it is out of a pack that not everybody has, or has rounds or, in a box, something of that in it. The scribe knows its scripts and answers that.
    std::function<bool(const Body&)> strange = [](const Body& b) { return b.def == content::kNone; };
    bool strange_itself(const Body& b) const { return more() && b.told == content::kNone && strange(b); }
    /// The same of this thing or of the one that leads its group: what hangs on such a gun is nothing without it. Not in a stack: there each is what it is.
    bool only_here(const Body&);
    static content::Index definition_of(::game::SerializableObjectRoot*);
    /// Of a gun that is loaded by opening it, wherever that is now. Null: it has none.
    static ::game::VirtualRigidbody* barrel_of(::game::GameObject* gun);
    /// The item that this object belongs to, whatever part of it that is; of the object that the game puts above a group:
    /// the one that leads it. 0: none, or one without a number. One that is going keeps its number until the object is gone.
    Thing of(::game::GameObject* any) const;
    Thing of(const il2::Object* any) const;
    /// Null: never there, gone or going.
    Body* find(Thing);
    /// Also one that is going. Null: never there or gone.
    Body* find_going(Thing);
    /// The item with this body or barrel, or 0. Costs a look into a table.
    Thing with_body(const ::game::VirtualRigidbody*) const;
    /// Gives it a number, or finds the one it has. Throws when it is no item.
    Body& add(::game::GameObject* root);
    void forget(Thing);
    /// A thing that nobody has heard of yet, for Port::births(). What is made here gets its number from add() too.
    Body& note(::game::GameObject* root, Origin, u64 key = 0, Thing from = 0);
    /// Of one that was noted: it comes from there after all, also when Port::births() has not told of it yet.
    void comes_from(Body&, Origin);
    /// The scene goes, or nobody looks at it any more. What still stands, because it belongs to the next scene already, is
    /// news once more.
    void start_anew();
    /// Nobody looks any more, not even when the scene goes. No number is given out twice.
    void forget_all();
    /// Forgets some of those that are gone, by turns: once per frame.
    void sweep();
    size_t size() const { return all_.size(); }
    int gone() const { return gone_; }  // forgotten since the start because they were gone
    /// All items of its group, first the one whose pose the game gives to the compound; for a gun that is open: the gun.
    /// Alone: only itself. What is going does not count. Things that a hand has gathered (rounds, magazines) are each for
    /// themselves, a stack that is stored or parked is a group.
    void group(Thing, std::vector<Body*>& out);
    template <class F>
    void each(F&& f) {
        for (auto& [number, body] : all_)
            if (there(*body)) f(*body);
    }

    /// What note() was told, for Port::births().
    std::vector<Born> born;
    /// While the scribe builds, the hook only collects here. What build() hands out gets its number from the scribe;
    /// everything else that was made is stored in it, and goes into `born`.
    bool building = false;
    std::vector<::game::GameObject*> made;

private:
    static bool there(const Body&);
    const ::game::VirtualRigidbody* leads_in(::game::CompoundRigidbody*) const;

    std::unordered_map<Thing, std::unique_ptr<Body>> all_;
    std::unordered_map<const void*, Thing> by_root_, by_body_;
    std::vector<Thing> turn_;  // for sweep()
    std::vector<Body*> joined_;  // for only_here()
    bool nameless_ = false;    // one has come that has no number, although the table is there
    Thing last_ = 0;
    int gone_ = 0;
};

}  // namespace coop::items
