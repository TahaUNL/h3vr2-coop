// The rules of a player's life, as far as others see it: which life it is, what comes off when he dies, how his
// body is thrown, who counts as alive, how long a corpse lies there.
#pragma once

#include <array>
#include <optional>
#include <span>
#include <vector>

#include "game/bodies/fields.hpp"
#include "game/puppet/puppet.hpp"

namespace coop::bodies {

/// Where on his body something was. While somebody sees it his body is what is hit (Target), and combat says where. Alone he is a box for
/// the game: then it is the place of the body that is nearest.
struct Spot {
    static constexpr int kNobodyKnows = -2, kHand = -1;
    int link = kNobodyKnows;  // puppet::Link, or one of these
    Vec3 at;                  // in the space of the link
};

/// A bullet or a fragment that has met him.
struct Piece {
    Vec3 at, way;      // world; the way of any length
    float energy = 0;  // joules that it would have left in one of the game's figures
    // A fragment of a grenade: where that has gone off, and the joules of everything that it throws around itself.
    Vec3 from;
    float thrown = 0;
    Spot spot;
};

/// What has cost my player health.
struct Hurt {
    enum class By : u8 {
        Bullet,
        Blow,   // blade, club, fist
        Blast,  // reaches all of him, and nobody knows where it hit
        Other,  // fall, laser, pit
    } by = By::Other;
    float amount = 0;     // before the difficulty was applied. 0: he is dead already, and only his limbs feel it
    Vec3 at;              // world; not for blasts
    Vec3 direction;       // world, any length: where the bullet, the blade, the blast went
    // Bullets only.
    std::vector<Piece> pieces;  // one shape of his can meet several at once, in different places
    float armour = 1;           // the share of the damage that his armour has let through
    float round = 1;            // what the kind of round makes of it (DamageSettings.DamageMultiplier)
    Spot spot;                  // of a blow, and of what a hand has stopped
    float cost = 0;             // what he has really lost of it: after the difficulty and all else that makes it less
};

/// What a hit gives to a body. By the forces with which the game pushes its own figures: a bullet hands over its
/// momentum, a grenade pushes every link with up to 20 newton seconds.
Push push_of(const Hurt&, int link);
/// Adds it to what the links do already. No link gets more than 8 m/s of it.
void add_push(puppet::Motions&, const Push&);

/// What it takes from each of his links, out of 100: by the numbers by which the game's own figures come apart. Blows and
/// blades take nothing here: who has struck him says what they do to his limbs (Limbs::strain).
std::array<float, puppet::kLinks> strain_of(const Hurt&, const puppet::Links&);
/// The wounds that it leaves, by the game's rule for its figure behind the mirror. Of bullets every link that was hit gets one, where it was
/// hit and for its share of the damage; a blast marks the side from which it came. A hand has no skin that could be painted.
std::vector<puppet::Mark> wounds_of(const Hurt&, const puppet::Links&);
/// What the game paints on its own figures of him for harm that leaves no wound (his hand was hit, he fell, a laser), by the same rule: at the skin that is nearest,
/// for what it has cost him. None: there was no place.
std::optional<puppet::Mark> only_for_me(const Hurt&, const puppet::Links&);
/// The link that is pushed by it.
int link_pushed(const Hurt&, const puppet::Links&);
/// The share of its fragments that a grenade there aims at this link, of a figure of the game.
float share_aimed_at(const Pose& link, Vec3 from);

/// How the links have moved in that time.
puppet::Motions motions_between(const puppet::Links& before, const puppet::Links& now, float seconds);
/// The same from one frame to the next, evened out over a few of them.
void measure(puppet::Motions&, const puppet::Links& before, const puppet::Links& now, float dt);

/// What an enemy's limbs can take. A player does not feel it, but it decides what comes off when he dies.
class Limbs {
public:
    void strain(int link, float integrity, float severed);
    /// He has got this share of all his health back. 1: he is as new.
    void mend(float share);
    u8 exploded() const;
    u8 severed() const;

private:
    float lost_[puppet::kLinks] = {}, cut_[puppet::kLinks] = {};
};

/// My own life.
class OwnLife {
public:
    /// True: it has changed. A new life begins with Arriving, and with Alive unless he comes out of a tube. Who is
    /// dead stays dead until one of these; who has not arrived cannot die.
    bool set(Life);
    /// Somebody comes back into a level in which he is out: he is dead, although he has not lived in it. Nobody has seen him fall, and nothing of him lies there.
    void lie_down();
    bool laid_down() const { return laid_down_ && state_.life == Life::Dead; }
    void count(int deaths) { state_.deaths = u8(deaths); }
    const LifeState& state() const { return state_; }

    void strain(int link, float integrity, float severed) { limbs_.strain(link, integrity, severed); }
    void mend(float share) { limbs_.mend(share); }
    /// By what hurts him at this moment. If he dies of it, this is how he falls.
    void pushed(const Push& push) { push_ = push; }
    /// Once per frame, after everything that happens in it: whether the game reports the blow or the death first, now
    /// it is known what has come off and how he falls. `by_blow`: the last push is fresh enough to have killed him.
    void settle(bool by_blow);

private:
    void begin();

    LifeState state_;
    Limbs limbs_;
    Push push_;
    bool settled_ = false, laid_down_ = false;
};

/// How one player counts.
struct Counted {
    bool here = false;    // he has an entity in this world
    bool silent = false;
    Life life = Life::Waiting;
};
Lives count_lives(std::span<const Counted>);

/// A corpse lies for 15 to 25 seconds, then its links burst one after the other and it is gone. By the same `seed`
/// it is the same time on every machine.
class CorpseClock {
public:
    CorpseClock(double now, u64 seed);
    /// The next link that bursts now, of those in `there` (bits); -1: none at the moment.
    int burst(double now, u8 there);
    double ends() const { return ends_; }
    /// There are too many of them: it does not wait for its time.
    void end(double now) {
        if (now < ends_) ends_ = next_ = now;
    }

private:
    double ends_, next_;
    u64 random_;
};

}  // namespace coop::bodies
