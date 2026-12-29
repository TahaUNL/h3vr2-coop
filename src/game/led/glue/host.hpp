// The host's half with the game: which things of guests are led, by whose hand, and one step of the physics after the other.
#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "game/led/glue/apart.hpp"
#include "game/led/glue/fists.hpp"
#include "game/led/glue/things.hpp"
#include "game/led/lead.hpp"

namespace game {
struct Collider;
struct MeleeWeapon;
struct Rigidbody;
}  // namespace game

namespace coop::rep {
struct Entity;
}

namespace coop::led::glue {

class Host {
public:
    // ---- registry
    void streamed(const rep::Entity&, double now);
    /// `left`: it is the host's because this one has left the session, or kNoPeer.
    void owner_changed(const rep::Entity&, rep::PeerId left, double now);
    void ended(rep::EntityId);

    // ---- frame
    /// Before the hits of the others are applied, after the items.
    void update(double now);
    void step(double now);
    void late();
    /// Everything goes back on its rails: this feature stops.
    void give_back(double now);
    void forget();

    // ---- from the hooks
    /// One thing, and what is known of it.
    struct One {
        rep::EntityId id = rep::kNoEntity;
        rep::PeerId who = rep::kNoPeer;
        Lead lead;
        Held held;
        bool placed = false;     // it is where it is wanted, or it stays where it was
        bool flies = false;      // he has thrown it, and nobody moves it any more
        rep::EntityId hangs_in = rep::kNoEntity;  // whose link has been told that it hangs on a hand
        int hangs_at = 0;
        /// It is the host's own since it sticks in an enemy, or since he has left, and out of this one's hand: his deed as long as the game takes it for thrown, and no hand has gripped it.
        rep::PeerId out_of = rep::kNoPeer;
        Powers arm;
        std::optional<Pose> turns;  // the way of a turn by stick, until the next step
    };
    /// Null: nobody leads it.
    One* led_by(::game::MeleeWeapon*);
    /// Whose deed it is what this weapon does.
    struct Striker {
        rep::PeerId who = rep::kNoPeer;
        Powers arm;
        bool leads = false;  // else it has left his hand, and the game asks its own flag
        explicit operator bool() const { return who != rep::kNoPeer; }
    };
    Striker striker(::game::MeleeWeapon*);
    /// It has touched this body.
    void touches(One&, ::game::Rigidbody*);
    bool may_strike(One&, ::game::Collider* touched);
    Stroke stroke(rep::EntityId thing, rep::EntityId enemy, rep::PeerId from, double said, double waited);
    Stroke stroke(items::Hand, rep::EntityId enemy, rep::PeerId from, double said, double waited);
    /// A guest's hand has touched this body. True: it is somebody's to whom it may do something.
    bool touches(Fists::One&, ::game::Rigidbody*);
    bool anything() const { return leading_ > 0; }
    bool anything_here() const { return leading_ + fists.leading() > 0; }
    /// This is the hand of a guest, or what it leads.
    bool is_led(const ::game::Rigidbody*) const;
    /// The first thing in a step. The blades look for themselves whether they are still in somebody, and they do so before step().
    void turns_again(One&);
    void numbers(std::string&) const;

    Fists fists;

private:
    One* find(rep::EntityId);
    One* one_of(::game::MeleeWeapon*);
    bool still_thrown(One&);
    One& known(rep::EntityId, rep::PeerId who);
    void begin(One&, double now);
    void end(One&, double now);
    void has_stood_still(double now);
    void look_who_is_led(double now);
    void look_for_enemies();
    void nobody_bumps_into_it();
    void leaps(One&);
    /// Those who are so near to `at` that a thing of this length can strike them, the nearest first. Valid until it is asked again.
    std::span<const Near> those_near(Vec3 at, float reach, rep::EntityId in, Lead&);
    void pull(One&, float dt);
    void pull(Fists::One&, float dt);
    Stroke counted(Stroke, const std::string& what, rep::EntityId enemy, rep::PeerId from, double waited);
    void hangs(One&, rep::EntityId, int link);
    void set_free(One&, const Wish&, const Pose& at);

    std::vector<std::unique_ptr<One>> all_;
    u32 done_ = 0, told_ = 0;  // strokes of guests: the host's game has seen to them, or they count as they were told
    int leading_ = 0, let_go_ = 0;
    std::vector<std::unique_ptr<Enemy>> enemies_;
    double shown_ = 0;  // host_time() at the end of the last frame: under that the others have been shown the enemies as they stood then
    double now_ = 0;
    double stood_ = 0;  // host_time() at which this machine has stood still last
    Powers hosts_;  // of my own player, in this frame
    std::vector<std::pair<const void*, rep::EntityId>> weapons_;  // of this frame: asked at every contact
    std::vector<Near> near_;
    std::vector<std::pair<Vec3, float>> flies_;  // what guests have thrown, and how near to it somebody can be struck
    std::vector<rep::EntityId> seen_;
    Apart apart_;
    std::vector<Apart::Side> sides_;
};

}  // namespace coop::led::glue
