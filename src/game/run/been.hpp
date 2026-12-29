// The runs that my player has been in lately, and whom each of them has freed. It belongs to his save, and is kept as long as that: whoever was
// freed in a run is found for everybody who has been in it, also for somebody who comes back when it is over or goes on another day, or whose game
// has been closed meanwhile (docs/SCENES.md, 3). Without the game.
#pragma once

#include "game/run/people.hpp"

namespace coop::run {

class Been {
public:
    struct Run {
        /// The same on all machines, and also when the run goes on another day: by then it is another object of the game. Whoever goes on by himself with
        /// the run of somebody else gives it another one: from there on these are two runs, and whom one of them frees is not free in the other.
        u32 number = 0;
        u8 freed = 0;      // one bit for each of kPeople: whom it has freed, as far as is known here. My player has got them, or is owed them
        bool own = false;  // it goes on under this number when it is my player who goes on with it
        u64 key = 0;       // scene::run_key()
        friend bool operator==(const Run&, const Run&) = default;
    };

    /// He is in it from now on. What is known of it already stays; its number alone is enough then.
    void enter(const Run& run);
    /// The one that he was in last. Null: none.
    const Run* last() const { return runs_.count > 0 ? runs_.begin() : nullptr; }
    const Run* of(u32 number) const;
    /// The last one with this key.
    const Run* with(u64 key) const;
    /// The last one has freed him.
    void frees(int who);
    /// Somebody says so. Who is new in it: each of them once for a run. Nobody, when he has not been in that run.
    u8 hears(const Freed& told);
    /// For others: the last one, and all of them that have freed somebody.
    FreedRuns told() const;
    /// The runs, by their keys, whose starting sets lie in my player's own hub, because he has gone home with them: the last one last. That outlives the note about
    /// a run, for he can give the note up and still come back into the run with somebody else.
    using Sets = Few<u64, kMostRuns>;
    Sets sets_at_home;

    /// As if these were not known to be free yet, in none of them.
    Been without(u8 who) const;
    /// The last one first.
    const Few<Run, kMostRuns>& runs() const { return runs_; }

    friend bool operator==(const Been&, const Been&) = default;

private:
    Run* find(u32 number);

    Few<Run, kMostRuns> runs_;  // the last one first
};

/// For the file. Appends to `out`.
void encode(const Been&, std::vector<u8>& out);
/// Bytes that make no sense are as good as none.
Been decode_been(Bytes);

}  // namespace coop::run
