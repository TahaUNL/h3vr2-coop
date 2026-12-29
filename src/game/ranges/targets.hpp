// The targets that a scene has from the start are the same for everybody: who hits one, wipes one or sends it to another
// distance does it for all. A course of the practical range has targets of its own, and a list of its own here.
//
// What the host's game makes of them is what the registry says. A guest's own bullets and buttons change his target at
// once; he tells the host what he has done and leaves this target alone until the host has answered. For everything
// else he follows the registry. So nobody waits for his own hit, every hit counts once, and a target that was hit by two
// players at the same moment, or while somebody was still loading, ends the same everywhere.
#pragma once

#include <string>
#include <vector>

#include "game/ranges/outbox.hpp"

namespace coop::ranges {

/// A target that was found in the scene.
struct Found {
    Class cls = Class::Steel;
    std::string path;  // names from the root of the scene
    Vec3 at;           // world
    u8 places = 0;     // the largest Look::place that it can have. One of the scene that must not be hit: 1
    Look look;         // as the scene was made, whatever has happened to it since
};

class TargetPort {
public:
    /// By its place in the list of the survey. False: it is not there any more.
    virtual bool read(int target, Look& out) = 0;
    /// Makes it look like this, and read() says so right after the call. `hit`: it was hit just now, with what is seen
    /// and heard of that; else as if it had been so for long.
    virtual void show(int target, const Look&, bool hit) = 0;

protected:
    ~TargetPort() = default;
};

/// What has to be done to get from one look to the other. Appends to `out`.
void difference(Class, const Look& from, const Look& to, std::vector<Act>& out);
/// Does it. False: it changes nothing, because it comes too late or makes no sense.
bool apply(Class, u8 places, const Act&, Look&);

class Targets {
public:
    explicit Targets(TargetPort& port) : port_(port) {}

    // ---- the scene
    void set_scene(std::vector<Found>);
    /// The targets of a course, `number` of its kind, as they were set up: in this order, which is the same everywhere.
    void set_course(std::vector<Found>, u32 number);
    void clear() { spots_.clear(); }
    int size() const { return int(spots_.size()); }

    // ---- both roles
    /// The registry says nothing (yet): another world, or another session.
    void forget();
    /// What the game has changed since the last look. `mine`: by my player's doing, the host has to hear of it.
    void look(double now, Outbox* mine);

    // ---- host
    /// Somebody else has done this. False: it does not count.
    bool act(const Act&);
    /// f(target, value) for each about which the registry is wrong. An empty value: it looks as the scene was made.
    /// f says whether the registry has taken it; if not it is told again.
    template <class F>
    void publish(F&& f) {
        for (Spot& s : spots_)
            if (!(s.seen == s.truth) && f(int(&s - spots_.data()), value(s))) s.truth = s.seen;
    }

    // ---- guest
    void told(int target, Bytes value);
    void answered(u32 number);
    /// `silent`: nothing is heard of the host.
    void follow(double now, bool silent);
    /// Everything here is as the registry says, and nothing is under way.
    bool at_rest() const;

private:
    struct Spot {
        int number = 0;  // in the list of the survey
        Class cls = Class::Steel;
        u8 places = 0;
        Look built{};    // by the scene
        Look seen{};     // at the last look
        Look truth{};    // by the registry
        Asked asked{};
        bool stuck = false;  // the game does not make it so; until the registry says something else
    };

    void take(const std::vector<Found>&, const std::vector<int>& order);
    bool read(const Spot&, Look&, bool swings);
    Bytes value(const Spot&);

    TargetPort& port_;
    std::vector<Spot> spots_;
    std::vector<Act> acts_;
    std::vector<u8> bytes_;
    bool followed_ = false;  // since forget(): from then on what is different is news and not a leftover
    u32 course_ = 0;         // its number; 0: they are those of the scene
};

}  // namespace coop::ranges
