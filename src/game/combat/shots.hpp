// A shot from the trigger to the picture on the other machines: writing it down while the game fires, and showing it
// at the moment for which its shooter is shown.
#pragma once

#include <optional>
#include <set>
#include <vector>

#include "game/combat/messages.hpp"

namespace coop::combat {

/// Watches one call of a firing function of the game and keeps what comes out of it: the random numbers in there
/// cannot be repeated elsewhere. The hooks report, in this order: begin, any number of projectile(), sound() and
/// flash(), end. An end can be missing when the game throws; the next begin or close() stands for it.
class ShotRecorder {
public:
    /// `start`: who, with what, from where.
    void begin(const Shot& start);
    bool running() const { return running_; }
    /// What is being recorded; only while running().
    const Shot& start() const { return shot_; }

    void projectile(Vec3 velocity);
    /// Something with a body leaves the muzzle instead.
    void launched(const Flight&);
    /// It is heard, and like this.
    void sound(bool subsonic, bool suppressed);
    void flash(float smoke, float flash);

    /// Null: nothing has happened, the chamber was empty.
    const Shot* end();

private:
    Shot shot_;
    std::vector<Vec3> velocities_;
    bool running_ = false, happened_ = false;
};

/// Puts many projectiles into the cone of a Shot.
void make_cone(Shot&, std::span<const Vec3> velocities);

/// Pictures of a load of birdshot: nobody counts them.
inline constexpr int kPellets = 40;
/// The velocities to show. The same shot gives the same ones everywhere. `all`: they can hurt, so none may be missing.
void spread_out(const Shot&, bool all, std::vector<Vec3>& out);

/// When to show something that a player or the host did at `time`.
enum class Moment : u8 { NotYet, Now, Missed };
struct Clock {
    double playback = 0;  // which moment of him is shown now; 0: nothing has been heard of him yet
    double now = 0;       // host time
};
Moment moment(double time, const Clock&, double patience);

/// A picture that comes later than this is left out: it would show what is long over.
inline constexpr double kLatePicture = 0.3;
/// Shots of enemies can hurt me, so they may come later. The registry drops them after a second.
inline constexpr double kLateBullets = 1.0;

/// Shots of the others that wait for their moment.
class ShotQueue {
public:
    struct Waiting {
        rep::PeerId from = rep::kNoPeer;
        rep::EntityId gun = rep::kNoEntity;
        double time = 0;
        Shot shot;
    };
    void add(Waiting);
    /// Takes out one whose moment has come, the oldest first. `clock(peer) → Clock`. Those that were missed are
    /// counted and thrown away.
    template <class F>
    std::optional<Waiting> next(F&& clock) {
        for (size_t i = 0; i < waiting_.size();) {
            const Waiting& w = waiting_[i];
            switch (moment(w.time, clock(w.from), w.shot.enemy != rep::kNoEntity ? kLateBullets : kLatePicture)) {
                case Moment::NotYet: i++; continue;
                case Moment::Now: return take(i);
                case Moment::Missed: missed_++; take(i); continue;
            }
        }
        return {};
    }
    void clear() { waiting_.clear(); }
    size_t size() const { return waiting_.size(); }
    u64 missed() const { return missed_; }

private:
    Waiting take(size_t i);

    std::vector<Waiting> waiting_;  // by time
    u64 missed_ = 0;
};

/// The log says of the others' shots what is heard of them here, but not of every one: once for each player, each gun with a silencer and
/// without, and each distance at which the game sounds different: beside me, under 20 m, under 100 m, farther.
class FirstHeard {
public:
    bool operator()(const Shot&, rep::PeerId from, float metres);
    /// Another session.
    void clear() { said_.clear(); }

private:
    std::set<u32> said_;
};

}  // namespace coop::combat
