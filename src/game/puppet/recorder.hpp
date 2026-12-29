// Writes down what the hit code of the game wants to do to puppets. The hooks on the functions of Blow open and close a
// stroke, the hooks on the leaves add to it and do not let the leaf happen (Paint excepted).
//
// Whatever comes through the functions of Blow is my player's: projectiles of others never get so far (docs/COMBAT.md, 2),
// and weapons that nobody holds or has thrown here do nothing. The attacker in the numbers of the game is no test for it,
// a fist has none. What reaches a leaf by another way is a blast or what follows from it, and counts for nothing.
#pragma once

#include <vector>

#include "game/puppet/puppet.hpp"

namespace coop::puppet {

class Recorder {
public:
    struct Stroke {
        Blow blow = Blow::Bullet;
        int link = kTorso;
        ::game::Component* weapon = nullptr;
        float strength = 0;
        /// How the weapon moves as seen from the link, in the space of the link. It stands in for the direction when the
        /// game gives none.
        Vec3 way;
        ::game::Component* blade = nullptr;
        /// A blade that comes out: where it had gone in, in the space of the link. It stands in for the place when the game's is not on him.
        Vec3 wound;
    };
    /// `puppet`: any number that names it, but not 0. A stroke that is still open is over: its function has thrown.
    void begin(u32 puppet, const Stroke&);
    void end() { puppet_ = 0; }
    /// The link of the stroke that was opened last.
    int open_link() const { return stroke_.link; }

    /// A leaf, with its own numbers in the space of the link. `link` -1: the leaf is about the whole body, and the link of
    /// the stroke counts. The recorder fills in what belongs to the stroke.
    void add(u32 puppet, Hit);

    /// Once per frame, before the first feature reads: from now on everything can be read that has come since the last
    /// time, whenever in the frame that was.
    void publish();
    std::span<const Hit> on(u32 puppet) const;
    /// f(u32 puppet, std::span<const Hit>)
    template <class F>
    void each(F&& f) const {
        for (size_t i = 0; i < here_.used; i++) f(here_.struck[i].puppet, std::span<const Hit>(here_.struck[i].hits));
    }

private:
    struct Struck {
        u32 puppet = 0;
        std::vector<Hit> hits;
    };
    struct List {
        std::vector<Struck> struck;  // keeps its memory; the first `used` count
        size_t used = 0;
        std::vector<Hit>& of(u32 puppet);
    };

    List coming_, here_;
    Stroke stroke_;
    u32 puppet_ = 0;   // of the open stroke; 0: none
    int link_ = -1;    // of its last leaf
    u32 number_ = 0;
};

}  // namespace coop::puppet
