// Decides at three doors whether somebody reads that his score will not count, does what he presses then, and says afterwards what was not
// sent. The same rule (mod/rest.hpp) answers here and at the gate, and what was said at the door holds: a sheet and a score never say two
// things.
#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "game/scores/sheet.hpp"
#include "mod/rest.hpp"
#include "mod/score_book.hpp"
#include "mod/score_gate.hpp"

namespace coop::scores {

/// He is about to go in.
struct Way {
    Door door = Door::Daily;
    i32 day = 0;        // of the daily run
    bool loads = true;  // another scene comes for it. Only a challenge of the range that stands begins without
    bool again = false;  // the makers' server says that he has had his run of this day (run/daily.hpp). Of a day in the book nobody has to say it
};

/// What the mod knows, and nobody here changes.
struct Known {
    const mod::Rest& rest;
    const mod::ScoreBook& book;
    const mod::ScoreGate& gate;
};

class Port {
public:
    // ---- the mod
    virtual void at_a_door() = 0;   // see mod::Rest
    virtual void without_it() = 0;
    virtual void goes_in() = 0;
    virtual bool note() const = 0;  // the box is not ticked. Kept in the settings
    virtual bool set_note(bool on) = 0;  // false: it cannot be kept, and counts until the game ends
    virtual void say(std::string_view title, std::string_view text) = 0;

    // ---- the game
    /// The sheet lies on the page of this door now, or it says something new. False: it cannot be shown. From inside the game's own call.
    virtual bool show(const Way& way, const panel::View& view) = 0;
    virtual void hide() = 0;
    /// He pulls the lever or presses the button once more: comes to at_door() again, unless the terminal is not ready any more.
    virtual void enter(const Way& way) = 0;
    /// The range of the challenge is loaded, and it begins there.
    virtual void load(const Way& way) = 0;

protected:
    ~Port() = default;
};

class Core {
public:
    Core(Known known, Port& port) : known_(known), port_(port) {}

    /// The game is about to let him in, and nobody else has refused. True: it may. False: he reads the sheet instead, and nothing has
    /// happened.
    bool at_door(const Way& way);
    /// A button of the sheet. From inside the game's own click: what it means is done with the next update().
    void press(const panel::Command& command);

    struct Now {
        bool sheet_stands = false;  // on a page that is shown, and he is near it
        bool guest = false;
        bool in_a_range = false;    // with leaderboards, and he can read
    };
    /// Once per frame.
    void update(const Now& now);
    /// Another scene: whatever was said here is over, and the sheet goes with its page.
    void scene_leaving();

    /// For the results of a daily run whose list lacks him: why. Empty: his score has been sent, or there is none.
    std::string note_for_results() const;
    /// For the page of the daily run in the hub.
    const DayWords* words_for_day(i32 day, DayIs is) const { return words_for(is, known_.book.has_day(day), known_.book.pays(day, false)); }

private:
    Reason reason_for(const Way& way) const;
    panel::View view_for(const Way& way, Reason reason) const;
    void let_in(const Way& way, Reason reason);
    void pass(const Way& way);
    void close();
    void obey(panel::Command::What what);
    void tell(const Now& now);

    Known known_;
    Port& port_;
    std::optional<Way> asks_;  // the sheet lies there
    panel::Command::What pressed_ = panel::Command::What::None;
    std::optional<Way> passes_;  // the call that comes is his answer
    bool guest_ = false;
    bool told_ = false;        // in this scene: that nothing of it counts
    bool told_next_ = false;   // at the door to the next one
    bool read_together_ = false, read_not_sent_ = false;  // in this scene
    bool read_not_kept_ = false;                          // since the game was started
    u32 answers_ = 0;          // of the gate, that were looked at
};

}  // namespace coop::scores
