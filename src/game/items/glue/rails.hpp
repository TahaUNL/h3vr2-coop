// How a group of things stands here: live, on rails, parked or gone. The functions of the port with these names
// (port.hpp says what each means); GamePort only forwards. Nothing throws, everything takes a thing that is gone.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "game/items/glue/things.hpp"

namespace coop::items {

class Anatomies;
struct Moving;

class Rails {
public:
    /// Scribe::arm: a grenade must not go off by itself on a machine that it does not belong to. Of its group.
    using Arm = std::function<void(Thing, bool mine)>;
    explicit Rails(Things&, Arm arm = {});
    ~Rails();
    Rails(const Rails&) = delete;
    Rails& operator=(const Rails&) = delete;

    // ---- the port. Also right for what Scribe::build() has just handed out, parked and unknown here.
    Pose pose(Thing);
    bool asleep(Thing);
    void make_live(Thing, Vec3 velocity);
    void put_on_rails(Thing);
    bool off_the_rails(Thing);
    void park(Thing);
    void move(Thing, const Pose&);
    void hide(Thing, bool hidden);
    void in_a_body(Thing, bool inside);
    void out_of_reach(Thing, bool);
    /// A bag that somebody else holds open (Port::in_a_hand).
    void open_in_a_hand(Thing bag, bool on, bool reachable);
    void lead(Thing);
    void unseen(Thing, bool);
    bool can_strike(Thing);
    bool stuck_in(Thing, Port::Cut&);
    bool adopt(Thing, const Port::Cut&);
    void hand_over(Thing from, Thing to);
    bool separate(Thing);
    void destroy(Thing);
    bool in_a_player(Thing);
    void let_players_pass(Thing, bool);

    // ---- life
    /// After each Core::update(), work() and late(), outside of Applying or inside: what one call could not finish. Things
    /// of a group that are destroyed one after the other go together, without the noise of taking a gun apart.
    void finish();
    /// Once a frame. What was destroyed is switched off at once, but a gun goes piece by piece, and many small things one after the
    /// other: for every shape that disappears the engine looks through all pairs of shapes that must not touch each other, and the
    /// doors of a level have tens of thousands. `all`: there is no later frame, or nobody sees this one.
    void bury(bool all = false);
    /// scene_leaving(): forgets everything, touches nothing.
    void clear();
    /// Things that still carry a marker of the mod although they are live here. Must be 0 whenever a scene ends.
    int marked_but_live();
    void numbers(std::string& line) const;

    // ---- for game/led, by items.hpp
    /// Of a group that is led: a hand that is none of the game pulls at it, or does not any more. Again and again, for the game forgets it when something is joined to it. `times`:
    /// so many times heavier than in the hand of my player.
    void in_a_hand(Thing, bool, float times = 1);
    /// Its blades come out of whom they are in, as if somebody had pulled them out.
    void draw_out(Thing);
    /// The same without a word, out of an enemy.
    void take_out(Thing);
    /// Port::leave_in_him()
    void leave_in_him(Thing);
    void comes_off_the_blades(Thing);
    /// What the physics moves of it.
    Moving moving(Thing);

    // ---- for Holding
    /// What is known of the insides of items.
    Anatomies& anatomies();
    /// A stack of rounds has come out of a pocket, and perhaps nobody holds it: with the next finish() it comes apart, as the
    /// game does it when a hand lets go of one.
    void loosen(Thing);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace coop::items
