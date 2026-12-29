// What of this feature works without the rest. Each part has a guard of its own: a mistake that comes again and again in
// one of them switches off this one, and the others go on.
#pragma once

#include "il2/guard.hpp"

namespace coop::ranges::glue {

struct Part {
    const char* title;
    Feature feature{"ranges"};  // the same name for all: after a crash the mod looks for the feature by it
    bool fits = true;           // this game has what it needs
    bool told = false;
};

struct Parts {
    Part deaths{"death in the challenge scenes"};
    Part kit{"what the courses may destroy"};
    Part scenery{"what is started, loaded and put out"};
    Part lessons{"lessons"};
    Part targets{"shared targets"};
    Part challenge{"the timed challenge"};
    Part course{"the courses"};
    Part player{"the way to one's place"};
    Part sight{"the black on this way"};  // alone, so that his sight comes back whatever else has given up

    template <class F>
    void each(F&& f) {
        for (Part* p : {&deaths, &kit, &scenery, &lessons, &targets, &challenge, &course, &player, &sight}) f(*p);
    }
    /// Says once which part has given up.
    void look();
    /// Another scene: whatever has failed may work in this one.
    void start_anew();
};

/// Runs `f` in the guard of a part. False: it has failed, or the part is off.
template <class F>
bool run(Part& part, const char* what, F&& f) {
    return guard(part.feature, what, f);
}

}  // namespace coop::ranges::glue
