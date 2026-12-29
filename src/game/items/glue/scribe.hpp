// Writes groups of things down and builds them again: the functions of the port with these names. Nothing in here knows
// about hands, rails or the registry. Nothing throws.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "game/items/glue/things.hpp"
#include "game/items/payload.hpp"

namespace game {
struct GridStorage;
}

namespace coop::items {

struct Lying;

class Scribe {
    struct Jobs;

public:
    explicit Scribe(Things&);
    ~Scribe();

    /// Of what only_here() is true nothing is written, neither beside the rest of its group nor out of a bag.
    void save(Thing, const Content* before, Saved& out, bool alone = false);
    /// Things::strange().
    bool strange(const Body&);
    /// Of my player, before save(): nothing happens but to a bag that has just come into this scene with him.
    void see_the_hammers(Thing bag);
    using Destroy = std::function<void(Thing)>;  // Rails::destroy
    /// The things come out parked. `made` of the table is empty again afterwards, whatever has happened. A bag with something in it is made empty and then filled, one thing with each call, before
    /// it comes out. `destroy`: only for such a one.
    Progress build(u32 job, const BuildOrder&, std::vector<Thing>& out, const Destroy& destroy = {});
    void cancel(u32 job, const Destroy& destroy = {});
    u32 mark(Thing);
    bool at_rest(Thing);
    bool hangs(Thing);
    // ---- bags (scribe_bags.cpp)
    bool is_bag(Thing);
    Progress follow(u32 job, Thing bag, const Changes&, const Destroy&);
    bool opened(Thing, Opened&);
    void show_open(Thing, const Opened&, bool held, bool at_once);
    /// It lies there, or nobody sees it any more: from now on it is as its content says.
    void is_in_no_hand(Thing);
    bool folds(Thing);
    /// Of the port.
    bool lay_of(Thing bag, Thing what, Lay& out, std::vector<Thing>& all);
    bool as_told(const std::vector<Thing>& all, const Content&);
    bool lies_in(const std::vector<Thing>& all, const Content& bag);
    bool laid(Thing bag, Thing what, Into& out, bool& stack);
    bool put_in(Thing bag, Thing what, const Into&);
    /// What lies at this place of a bag of my player's. False: something else, or another number of it.
    bool lies_at(Thing bag, const Lay&, std::vector<Thing>& out);
    /// These come out of it now, and are written down in this order from now on.
    void keep_the_order(const std::vector<Thing>&);

    /// Works::thrown_by() of this one thing.
    rep::PeerId thrown_by(Thing);
    /// Something on its group, a crane, a lid, hangs elsewhere than the others have it. Only mark() in every frame finds out whether it rests there.
    bool may_swing(Thing);

    /// What goes off by itself (a grenade, a mine) must not do so on a machine that it does not belong to. Of its group;
    /// called by whoever puts it on rails, parks it or makes it live.
    void arm(Thing, bool mine);
    /// Once per frame, after the game's scripts: some of a thing can only be written after its first Start().
    void late();
    /// Behind a loading screen: the first text takes longer.
    void warm_up();
    /// scene_leaving(): forgets everything, touches nothing.
    void clear();
    void numbers(std::string& line) const;
    /// What the game had against the last thing that could not be written or built.
    const char* last_error() const;

private:
    struct Filling;
    struct Shelf;
    /// The game itself makes or writes something just now, or changes the scene.
    static bool busy();
    void clear_away(int first_new, const std::vector<Body*>& bodies);
    void finish_stored(const std::vector<Body*>& group, std::span<const Extra>);
    void put_at_rest(const std::vector<Body*>& group, const std::function<void()>& meanwhile);
    void read_inside(const Body& holder, int& part, double now, std::vector<Extra>& out);
    void write_inside(const std::vector<Body*>& group, std::span<const Extra>);
    void write_stored(const Body&, int part, std::span<const Extra>, bool awake);
    void picture_anew(const Body&);
    void note_shelf(const Body& bag, const std::string& text, std::span<const Extra>);
    Shelf* shelf_of(const Body& bag);
    void in_the_same_words(const Body& bag, Payload&);
    Progress change(Filling&, Body& bag, const Changes&, const Destroy&);
    static void lie_as_told(::game::GridStorage_GridStored& stored, const Pose& told);
    static void fit_as_told(::game::GridStorage_GridStored& stored, ::game::Transform& proxy, Quat told);
    bool put_new(Filling&, ::game::GridStorage*, const Lying&, const Changes&, Shelf&);
    Progress fill(u32 job, const BuildOrder&, std::vector<Thing>& out, const Destroy&);
    void fold();

    Things& things_;
    std::unique_ptr<Jobs> jobs_;
};

}  // namespace coop::items
