// What is held and hung on a player, seen in the mirror of the hub (docs/BODIES.md, section 4). That mirror has no camera: behind its pane stands
// a second figure. So everything that is drawn of a thing is there a second time as well: plain pictures, twins, below one object that stands at
// the glass and has the scale (1, 1, -1). In the pose that the real one has in the space of the glass each of them is its exact reflection.
//
// This file decides which twins there are, in which order they are made, when they are looked at and when they go. It knows no class of the game.
#pragma once

#include <vector>

#include "base/math.hpp"
#include "base/types.hpp"

namespace coop::mirror {

/// How something that is drawn looks at this moment.
struct Look {
    bool drawn = false;      // the rest counts only then
    Pose at;                 // world
    Vec3 scale{1, 1, 1};     // world
    u64 mesh = 0, paint = 0;  // other numbers: another mesh, another first material
    friend bool operator==(const Look&, const Look&) = default;
};

/// What is behind it: the game, or a made-up scene. A thing is an object with all that is drawn below it; each of these is a part, with a number
/// from 0 on that search() gives.
class Scene {
public:
    virtual ~Scene() = default;

    /// The thing with this key is to have twins from now on. `key`: of the call of Twins::seen() that is running. Not negative.
    virtual int open(u64 key) = 0;
    /// All twins of it go, and it is forgotten. Also right when the scene has taken either of them.
    virtual void close(int thing) = 0;
    /// Its object lives, and so do its twins.
    virtual bool alive(int thing) = 0;
    /// World pose of its object, once before a look at its parts. That object itself may be switched off, as everything is that a player has put away.
    virtual Pose pose(int thing) = 0;

    struct Found {
        int was = -1;     // the number that it has had so far, with the twin that it has; -1: it is new
        Vec3 middle;      // of its mesh, in its own space
        float radius = 0;  // around that; 0: nobody knows, as of a text that has not been written yet
    };
    /// Looks for everything that can ever be drawn of it, and numbers it anew. False: nothing has changed, and `out` is left alone.
    virtual bool search(int thing, std::vector<Found>& out) = 0;
    virtual void read(int thing, int part, Look& out) = 0;

    /// Puts all of its twins where it is to be seen: in the space of the glass, on the side of the players.
    virtual void place(int thing, const Pose& in_the_glass, float scale) = 0;
    virtual void show(int thing, bool on) = 0;
    /// A twin of this part, not shown yet. False: there can be none of it, and it is not asked for again.
    virtual bool make(int thing, int part) = 0;
    /// Gives it the mesh and the materials that the real one has now.
    virtual void dress(int thing, int part) = 0;
    /// Relative to the object of the thing.
    virtual void put(int thing, int part, const Pose& beside, Vec3 scale) = 0;
    virtual void show(int thing, int part, bool on) = 0;
};

/// What one costs at most in a frame, and how often it is looked at whether there is something new.
struct Tuning {
    int made = 12;        // twins
    int searched = 3;     // things that are looked through for the first time
    int closed = 2;       // things whose twins go
    double again = 0.25;  // seconds: a thing in a hand is looked through again
    double later = 1.5;   // one that hangs somewhere
    double kept = 2;      // the twins of what is not seen any more: a hand puts something away and takes it out again
};

class Twins {
public:
    explicit Twins(Scene& scene, const Tuning& tuning = {}) : scene_(scene), tune_(tuning) {}

    // ---- in every frame in which my player stands before the glass
    /// `glass`: z is the direction in which it reflects. `eyes`: of my player.
    void begin(const Pose& glass, Vec3 eyes, double now);
    /// This one is to be seen: with its object at `at` (world) and `scale` times as large as it is. `moves`: something in it can move by itself, so it
    /// is looked at in every frame. `made_of`: another number says that something has been joined to it or taken off. Only the first call in a frame counts.
    /// Returns the number that the scene has given it; -1: it cannot be seen.
    int seen(u64 key, const Pose& at, float scale, bool moves, u32 made_of = 0);
    void end();

    /// He does not stand there any more: once per frame until it is true. Nothing is left then.
    bool put_away(double now);
    /// The scene has ended: nothing is touched any more.
    void forget() { things_.clear(); }

    bool empty() const { return things_.empty(); }
    int things() const { return int(things_.size()); }
    int twins() const;

private:
    struct Part {
        Scene::Found it;
        Look now;                 // as it was read last …
        Pose beside;              // … and where, seen from the object of the thing
        bool near = true;         // large enough to be seen from here
        bool made = false, shown = false, never = false;
        // what its twin has got
        Pose put;
        Vec3 scale;
        u64 mesh = 0, paint = 0;
    };
    struct Thing {
        u64 key = 0;
        int number = -1;
        bool seen = false, shown = false, moves = false, searched = false;
        u32 made_of = 0, searched_of = 0;
        double searched_at = -1e9, seen_at = 0;
        Pose at;                  // in the space of the glass
        float scale = 1;
        bool placed = false;      // its twins have got that
        Pose put;
        float put_scale = 1;
        Pose judged;              // where it was when it was last decided which of its parts are seen
        bool waits = true;        // for twins
        std::vector<Part> parts;
    };

    void search(Thing&);
    void look(Thing&);
    void follow(Thing&);
    void leave(Thing&);
    void drop_the_dead();
    void close_some();

    Scene& scene_;
    Tuning tune_;
    Pose glass_;
    /// In the space of the glass and behind it: from there a thing is as far away as its image is from the real eyes.
    Vec3 eyes_;
    double now_ = 0;
    std::vector<Thing> things_;
    std::vector<Scene::Found> found_;
    std::vector<Part> before_;
    struct Wanted {
        float size = 0;           // by the distance
        size_t thing = 0, part = 0;
    };
    std::vector<Wanted> wanted_;
};

}  // namespace coop::mirror
