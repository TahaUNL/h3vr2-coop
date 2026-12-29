// When the mod sleeps for somebody who plays alone and does not want it then, and whether what he does in the scene that
// stands counts for a leaderboard: only what was done alone, and asleep from the first moment of the scene. Nothing of the
// game is in here; the mod asks once per frame and once between two scenes, and does what the answer says.
#pragma once

#include "base/mutation.hpp"
#include "base/types.hpp"

namespace coop::mod {

class Rest {
public:
    struct Now {
        bool off = false;       // he has switched the mod off for when he plays alone
        bool session = false;   // others are here or could be, or the way back to a lost host is looked for
        bool others = false;    // … and it is not only that his game is open
        bool lost = false;      // … and it is only that way back: nobody is here
        bool noted = false;     // a run with others waits to be opened again: only a mod that is awake does that
        bool can_rest = false;  // Modules::can_rest(false). Only looked at when wants_to() says so
    };
    /// The scene that comes. When nobody knows it is the same once more.
    struct Next {
        bool results = false;   // of the level that has just gone
        bool board = false;     // there is a leaderboard for what is done in it
        bool can_rest = false;  // Modules::can_rest(true)
        bool in_time = false;   // nothing of it lives yet
    };
    enum class Does : u8 { Nothing, Sleep, Wake };
    /// What has spoiled it. The worst counts, not the last.
    enum class Why : u8 { Nothing, Mod, Open, Lost, Others };

    /// The game starts, and there is no scene yet.
    Does begins(const Now&);
    /// Once per frame, before anything is received.
    Does look(const Now&);
    /// It would sleep if it could.
    bool wants_to(const Now& now) const { return now.off && !asleep_ && !now.session && !now.noted && !touched_; }
    /// The old scene is gone, and everybody has heard of it. The results of a level belong to it: nothing changes then.
    Does scene_over(const Now&, const Next&);
    /// Others are here from now on. The mod is woken first.
    void session_begins();

    /// "Without it": asleep in the next scene, when there is a leaderboard for it, and until one comes for which there is none.
    void without_it() { without_ = true; }
    /// He wants it back all the same.
    void with_it() { without_ = false; }
    /// He begins anew at some door. What he has said at the last one, from which he has not got away, is over.
    void at_a_door() { without_ &= asleep_ || COOP_MUT("without_it_through_another_door"); }
    /// It sleeps, or will in the next scene, although he has not switched it off.
    bool for_this_time() const { return without_; }
    /// He goes there now, and has been told that it will not count, or nothing because it will. A no holds, whatever happens until
    /// the scene is there. Said at every door, also when there was nothing to say.
    void goes_in() { told_ = next_why(); }

    bool asleep() const { return asleep_; }
    /// Since before this scene began the mod has slept, and nobody else could have been here.
    bool clean() const { return clean_; }
    /// The same of the next one, if there is a leaderboard for it and he went now.
    bool next_is_clean() const { return next_why() == Why::Nothing; }
    /// The same if he went "without it".
    bool clean_without_it() const { return spoils(now_, !now_.noted) == Why::Nothing; }
    Why why() const { return why_; }
    Why next_why() const;
    /// What he does here would go to a leaderboard. Not any more at the results.
    bool attempt() const { return clean_ && board_ && !over_; }

private:
    static Why spoils(const Now&, bool asleep);

    Now now_;
    bool asleep_ = false, clean_ = false, touched_ = false, board_ = false, over_ = false;
    bool without_ = false;
    Why told_ = Why::Nothing, why_ = Why::Mod;
};

}  // namespace coop::mod
