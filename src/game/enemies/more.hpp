// More enemies in a level that was made for more than one player (docs/ENEMIES.md, 2). The game puts its own there first, and a larger
// level brings more of them by itself. Then they are counted, and as long as there are too few one patrol after the other is added. How
// many there are to be, and where it stops, is in run/size.hpp.
#pragma once

#include <optional>
#include <vector>

#include "base/types.hpp"

namespace coop::enemies {

/// Who lives, without the people one can talk to and without the dummies that stand about in a store.
struct Census {
    int fighters = 0, civilians = 0, drones = 0;
    int with_a_brain() const { return fighters + civilians; }
    friend bool operator==(const Census&, const Census&) = default;
};

/// The infected live there, and infected are those whom the game sends when an alarm rings. But it sends them on the side of the guards, and
/// then they and those who live there fight each other instead of coming for a player. So here they belong to the infected.
constexpr bool wave_is_infected(int stage) { return stage == 3; }

class More {
public:
    struct Level {
        int stage = -1;  // run::stage_of(); -1: none of the campaign, and nobody is added
        int players = 1;
        i32 seed = 0;
    };

    // ---- what the game does while it makes the level
    /// It has sent patrols into another hall.
    void hall() { halls_++; }
    /// The seed for the patrols of the next hall. The game gives the same one to all of them, so in one level a single walker is in every
    /// hall and in another one two pairs are, and the more halls, the further that goes apart. In a larger level each hall has luck of its own.
    i32 luck_of_next_hall(i32 seed) const;

    struct Patrol {
        int hall = 0;  // in the order in which they were told
        i32 seed = 0;  // for the game: its own again would bring the same luck and the same kind once more
        friend bool operator==(const Patrol&, const Patrol&) = default;
    };
    /// Whom to add next. `now`: everybody who lives there, also whom the last one has brought. Nothing: it is enough.
    std::optional<Patrol> next(const Level& level, const Census& now);
    /// So many are to fight in this level, more or less by its seed.
    static float wanted(const Level& level);

private:
    void plan(const Level& level);

    int halls_ = 0;
    std::vector<Patrol> patrols_;
    size_t done_ = 0;
    int drones_ = 0;  // when there were enough of them for the first time
    bool planned_ = false;
};

}  // namespace coop::enemies
