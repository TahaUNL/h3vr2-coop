// What my player's hands, holsters and bags have, taking it out and putting it in, and the invisible handles by which he
// grips what somebody else has. The functions of the port with these names (port.hpp says what each means); GamePort only
// forwards. Nothing throws. Class Handle of items.hpp is defined here too, and works without an object of this class.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "game/items/glue/things.hpp"

namespace coop::items {

class Rails;

class Holding {
public:
    Holding(Things&, Rails&);
    ~Holding();
    Holding(const Holding&) = delete;
    Holding& operator=(const Holding&) = delete;

    // ---- the port
    void held(Hand, std::vector<Thing>& out);
    EntityId handle_in(Hand);
    bool grasping(Hand);
    void in_slots(std::vector<Thing>& out);
    Spot where(Thing);
    void stored_in(Thing, std::vector<Thing>& out);
    bool irreplaceable(Thing);
    bool card(Thing);
    /// Asked of whatever is in a hand, in every frame.
    bool is_bag(Thing);
    bool jumped(Thing);
    /// A script of the game has put it somewhere else in one go.
    void has_jumped(Thing);
    void take_away(Thing);
    /// Each of these, which has come out of this bag in this frame, back to where it was, and nothing else: also when it was in a stack with others.
    void put_into(Thing bag, const std::vector<Thing>&);
    /// The first one off a stack that lies in a grid, as its trigger does it: the rest stays in there.
    bool take_one_off(Thing first);
    /// Of a stack of rounds that is put away: all of it comes out, and each is for itself. False: it is not in one.
    bool unstack(Thing);
    void open_hand(Hand);
    bool put_in_hand(Hand, Thing);
    bool put_on_him(Thing);
    void set_handle(EntityId, u16 def, const Pose&, const Place* on = nullptr, Vec3 moved = {}, Thing like = 0);
    void no_handle(EntityId);
    /// Before show_pockets().
    void lock_pocket(const Place&, u16 def, Vec3 moved);

    // ---- life
    /// Once per frame, before Core::late(): has my player turned in a step, or teleported?
    void late();
    /// Once per frame, after Core::late(): the pockets of the friends, where they stand now.
    void show_pockets(float dt);
    /// Until the next show_pockets().
    void hide_pockets();
    /// scene_leaving(): forgets everything, touches nothing.
    void clear();
    void numbers(std::string& line) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace coop::items
