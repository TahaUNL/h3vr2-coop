// The players in the game's AI world. Our own player is there by himself; each of the others gets an entity at
// his head, made with the numbers that the game gives our own. Who may be seen and shot, and when, is decided
// here; also what the enemies do when "a player is near" was meant and only our own was asked.
#pragma once

#include <array>
#include <memory>
#include <span>
#include <vector>

#include "base/math.hpp"
#include "rep/types.hpp"

namespace coop::enemies {

/// What he has in his hands, as far as enemies care: neutral guards get angry about it.
struct Armed {
    bool melee = false, firearm = false;
    struct Aim {
        bool there = false;
        Vec3 from, direction;
        friend bool operator==(const Aim&, const Aim&) = default;
    } aim[2];
    friend bool operator==(const Armed&, const Armed&) = default;
};

/// One player as he is in this frame.
struct PlayerNow {
    bool here = false;    // he has a body in this world, dead or alive
    bool alive = false;   // and not in his tube or on his way out
    bool ghost = false;   // powerup
    bool silent = false;  // his machine stands still
    Pose eyes;
    Armed armed;
};

/// An entity in the AI world with a transform of its own, for a player at his head.
class AiBody {
public:
    /// Ends the transform; seconds after retire(), because who had him as a target may still look at it.
    virtual ~AiBody() = default;
    /// In every frame: whoever aims at him looks at the head itself. `told`: the AI world gets to know it too, for whoever
    /// looks around.
    virtual void move(const Pose&, bool told) = 0;
    /// Not visible: nobody perceives him. What enemies knew of him they forget by themselves.
    virtual void set_visible(bool) = 0;
    /// Enemies who had him as a target drop him at once.
    virtual void set_neutral(bool) = 0;
    virtual void arm(const Armed&) = 0;
    /// The entity is gone for everybody.
    virtual void retire() = 0;
};

class AiWorld {
public:
    /// Null: the AI world is not there yet.
    virtual std::unique_ptr<AiBody> make(rep::PeerId, const Pose& eyes) = 0;
    /// Something that can be aimed at and that nobody perceives.
    virtual std::unique_ptr<AiBody> make_aim_point(const Pose&) = 0;
    /// Our own player's entity, which the game made and moves.
    virtual void set_own_neutral(bool) = 0;

protected:
    ~AiWorld() = default;
};

/// Entities that are marked as gone and whose objects follow some seconds later.
class Retired {
public:
    void add(std::unique_ptr<AiBody>);
    /// Once per frame.
    void update();
    void clear() { bodies_.clear(); }
    bool empty() const { return bodies_.empty(); }

private:
    struct One {
        std::unique_ptr<AiBody> body;
        int frames = 0;
    };
    std::vector<One> bodies_;
};

class Players {
public:
    explicit Players(AiWorld& world) : world_(world) {}

    struct Rules {
        bool host = false;
        /// Enemies here are everybody's. Not in the hub: the people there belong to one player each.
        bool shared = false;
    };
    /// Once per frame, `now[self]` is our own player. When the session is over: with nobody in it and no rules, as
    /// long as busy().
    void update(rep::PeerId self, std::span<const PlayerNow, rep::kMaxPeers> now, Rules, double time);
    bool busy() const;
    /// The scene goes, and everybody who could look at them.
    void scene_leaving();

    /// Null: he has none.
    AiBody* body(rep::PeerId) const;
    /// How many of the others enemies can see just now.
    int seen() const;

    /// Host: somebody is within `range` metres. `others_only`: not our own player.
    bool anybody_near(Vec3, float range, bool others_only = false) const;
    /// Host: the game wants to freeze what our own player cannot see. It may, unless another player can. Never who
    /// lies there: the game would stand him up like a column, dead or not.
    bool may_freeze(Vec3 where, bool lies) const { return !lies && !anybody_near(where, 45, true); }

private:
    struct One {
        std::unique_ptr<AiBody> body;
        bool visible = false, neutral = false;
        Armed armed;
        double told_at = 0;
        double retry_at = 0, pause = 1;
    };
    void retire(One&);

    AiWorld& world_;
    std::array<One, rep::kMaxPeers> ones_;
    Retired retired_;
    bool own_neutral_ = false;
    std::array<Vec3, rep::kMaxPeers> eyes_{};
    std::array<bool, rep::kMaxPeers> counts_{};
    rep::PeerId self_ = rep::kNoPeer;
};

}  // namespace coop::enemies
