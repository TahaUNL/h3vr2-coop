// The port of the core with the game behind it. It decides nothing: things, scribe, rails and holding do the work, and
// what the other features know is asked of them.
#pragma once

#include "game/items/glue/holding.hpp"
#include "game/items/glue/rails.hpp"
#include "game/items/glue/scribe.hpp"
#include "game/items/glue/things.hpp"
#include "game/items/port.hpp"
#include "il2/guard.hpp"

namespace coop::items {

/// The guard around one of many things. It is never switched off: one gun that cannot be read must not stop the others.
struct Patient : Feature {
    Patient() : Feature{"items"} { trip_seconds = 0; }  // the same name: after a crash the mod looks for the feature by it
};

class GamePort final : public Port {
public:
    Patient singles;
    Things things;
    Scribe scribe{things};
    Rails rails{things, [this](Thing t, bool mine) { scribe.arm(t, mine); }};
    Holding holding{things, rails};

    /// Everything that the scene makes by itself is there, and its fuses have names. What is born before that is held back:
    /// nobody could say yet what is whose.
    static bool scene_is_finished();

    // ---- what the game has
    void births(std::vector<Born>& out) override;
    void held(Hand, std::vector<Thing>& out) override;
    EntityId handle_in(Hand) override;
    bool grasping(Hand) override;
    void in_slots(std::vector<Thing>& out) override;
    Spot where(Thing) override;
    void group(Thing, std::vector<Thing>& out) override;
    void stored_in(Thing, std::vector<Thing>& out) override;
    bool irreplaceable(Thing) override;
    bool more_here() override;
    bool only_here(Thing) override;
    bool strange(Thing) override;
    u16 tell_as_another(Thing, bool on) override;
    bool card(Thing) override;
    bool hangs(Thing) override;
    bool opened(Thing, Opened&) override;
    Pose pose(Thing) override;
    bool jumped(Thing) override;
    bool asleep(Thing) override;
    bool stuck_in(Thing, Cut& out) override;
    u32 mark(Thing) override;
    bool at_rest(Thing) override;
    void save(Thing, const Content* before, Saved& out, bool alone = false) override;

    // ---- making and ending
    Progress build(u32 job, const BuildOrder&, std::vector<Thing>& out) override;
    void cancel_build(u32 job) override;
    bool is_bag(Thing) override;
    Progress follow(u32 job, Thing bag, const Changes&) override;
    void destroy(Thing) override;

    // ---- how a group stands
    void make_live(Thing, Vec3 velocity) override;
    void put_on_rails(Thing) override;
    bool off_the_rails(Thing) override;
    void park(Thing) override;
    void move(Thing, const Pose&) override;
    void hide(Thing, bool hidden) override;
    void in_a_body(Thing, bool inside) override;
    void out_of_reach(Thing, bool) override;
    void in_a_hand(Thing bag, bool on, bool reachable) override;
    void show_open(Thing bag, const Opened&, bool held, bool at_once) override;
    bool folds(Thing bag) override;
    bool near_a_hand(Thing bag) override;
    bool lay_of(Thing bag, Thing what, Lay&, std::vector<Thing>& all) override;
    bool as_told(const std::vector<Thing>& all, const Content&) override;
    bool lies_in(const std::vector<Thing>& all, const Content& bag) override;
    bool take_out(Thing bag, const Lay&, std::vector<Thing>& out) override;
    bool laid(Thing bag, Thing what, Into&, bool& stack) override;
    bool put_in(Thing bag, Thing what, const Into&) override;
    void put_back(Thing bag, const std::vector<Thing>&) override;
    bool moved_here(EntityId body) override;
    void lead(Thing) override;
    void unseen(Thing, bool) override;
    bool can_strike(Thing) override;
    Strikes strikes(u16 def) override;
    bool adopt(Thing, const Cut&) override;
    void hand_over(Thing from, Thing to) override;
    void draw_out(Thing) override;
    void leave_in_him(Thing) override;
    void comes_off_the_blades(Thing) override;
    bool separate(Thing) override;
    bool in_a_player(Thing) override;
    void let_players_pass(Thing, bool) override;

    // ---- my player
    void take_away(Thing) override;
    void open_hand(Hand) override;
    bool put_in_hand(Hand, Thing) override;
    bool put_on_him(Thing) override;
    bool stands_at(Vec3& out) override;

    // ---- what others have
    std::unique_ptr<Picture> picture(EntityId, u16 def) override;
    std::unique_ptr<Look> look(EntityId, u16 def) override;
    void set_handle(EntityId, u16 def, const Pose&, const Place* on, Vec3 moved, Thing like) override;
    void no_handle(EntityId) override;
    void lock_pocket(const Place&, u16 def, Vec3 moved) override;
    bool pose_of(EntityId body, int link, Pose& out) override;
    bool is_person(EntityId body) override;
    bool a_stranger(EntityId body) override;
    bool slot_pose(PeerId, u8 slot, Pose& out, Pose& body) override;
    bool away(PeerId) override;
    InTube in_tube(PeerId, u8 hands, Vec3& moved) override;
    const Measures* measures(u16 def) override;
    void unholstered(Thing, Hand) override;
    void holstered(Thing) override;
    bool eyes(PeerId, Vec3& out) override;
    bool let_player_take(Thing, PeerId) override;
    bool sample_due(EntityId enemy) override;
    double sample_interval(EntityId enemy) override;
    void led_by_a_blade(EntityId enemy) override;

    // ---- the scene
    bool sells(u8 store) override;
    bool on_a_shut_shelf(u16 def, const Vec3&) override;
    void comes_to_me(Thing, bool by_itself) override;
    bool belongings_stay_with_their_owner() override;
    void clear(Clear) override;

private:
    /// f() in a guard, and what it says; `otherwise` when it has failed.
    template <class R, class F>
    R ask(const char* what, R otherwise, F&& f) {
        R answer = otherwise;
        return guard(singles, what, [&] { answer = f(); }) ? answer : otherwise;
    }

    const Scribe::Destroy take_out_of_the_world_ = [this](Thing t) { rails.destroy(t); };
    Origin origin_of(const Body&);
    bool in_my_hands(Thing);

    std::vector<Body*> bodies_;  // for group()
    std::vector<Thing> held_;    // for in_my_hands()
    int derailed_ = 0;
};

}  // namespace coop::items
