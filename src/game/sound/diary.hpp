// Numbers alone do not say which of the 571 events has a wrong letter in roles.txt. So the first time in a session that
// something happens to an event, one line in the log names it. What should not happen is a warning; what the gate says
// about ordinary sounds is only there for whoever looks for one that is missing (debug log). What becomes of a sound that
// only its maker was to hear stands in every log.
#pragma once

#include <utility>
#include <vector>

#include "game/sound/port.hpp"
#include "game/sound/table.hpp"

namespace coop::sound {

class Diary {
public:
    enum class What : u8 {
        Told,       // the others hear it from me
        NotHere,    // the game wanted to play it here, and somebody else tells it
        ForOthers,  // somebody has told what only he was to hear, and something else is heard of it here (others.hpp),
        HisOwn,     // or nothing
        // From here on something is wrong.
        Twice,      // told by somebody although this machine had heard it already, and it was no collision
        Unknown,    // this build of the game does not have it
        GivenUp,    // a long one that nobody has ended
    };

    explicit Diary(const Table&);
    /// Another session.
    void clear();
    void note(const Event&, What, Source::Is from);
    void note(const Event&, What, rep::PeerId by);
    /// ForOthers or HisOwn. `as`: what is heard of it here; none: nothing.
    void heard(const Event& his, const Event& as, rep::PeerId by);
    /// A cry of another player is heard here. Once for each of them, and once for how he cries when he dies or falls into a pit.
    void cried(rep::PeerId by, bool dying, float metres);

private:
    /// False: this was said before.
    bool first(const Event&, What);
    void write(const Event&, What, const char* about);

    const Table& table_;
    std::vector<u8> said_;  // one bit for each What
    u32 cried_ = 0;         // two bits for each player
    std::vector<std::pair<Event, u8>> strangers_;  // the same for events that the table does not have, the first few
};

}  // namespace coop::sound
