// The host's half: one thing of a guest, from the first word about his hand until nobody pulls at it any more. What is wanted of the copy, whether it is
// what one sees, and which of the strokes that he tells count: those at pictures, or what the copy does.
#pragma once

#include <algorithm>
#include <vector>

#include "game/led/law.hpp"
#include "game/led/wish.hpp"
#include "rep/interp.hpp"

namespace coop::led {

/// A stroke that a guest has told, as his picture of somebody has felt it.
enum class Stroke : u8 {
    Counts,   // there is no copy that would do it
    Nothing,  // the copy does it, or has not met him
    Later,    // that cannot be said yet: ask again with the next frame
};

class Lead {
public:
    static constexpr double kSilent = 0.3;       // seconds without a word of him: nobody pulls any more, and it hangs there
    static constexpr double kStays = 0.25;       // so long after the last contact one still sees the copy; so long after the end his strokes are its
    static constexpr double kOut = 0.25;         // the blade has been out of him for so long here: he hears of it
    static constexpr float kAnotherWay = 0.1f;   // metres: of two at once one goes another way than the copy, and it can pass him …
    static constexpr double kWaits = 0.15;       // … then his stroke waits so long for it
    static constexpr double kSpared = 0.25;      // and if it counts, the copy does nothing to him for so long
    static constexpr double kPatience = 0.5;     // a stroke waits no longer than this for the moment at which it was done

    // ---- what he says
    /// A new value of the stream. `time`: the moment of his at which he has said it; `now`: this machine's own clock.
    void hears(double time, const Wish&, double now);
    /// Somebody else has it now, and says nothing yet. What stands here goes on as it is.
    void changes_hands(double now);
    /// This machine has stood still until this moment of the host's clock. What he has done since the moment of his that was played last has not been done here and never will be: it counts as he
    /// has told it, and the copy does not play it back.
    void stood_still(double until);
    /// Once per frame.
    void frame(const rep::Playback&, double now);
    /// Where his hand wants it. Null: nobody pulls.
    const Wish* wish() const { return pulls_ ? &wish_ : nullptr; }
    /// He has said that it is over: the copy goes, also out of whom it is in.
    bool over() const { return over_; }
    /// For so long nothing has come of him, seconds, or it is led.
    double quiet(double now) const { return now - std::max(heard_, began_here_); }
    /// Nobody has pulled for so long that he can be forgotten.
    bool forgotten(double now) const { return !leads_ && now - ended_here_ > 1 && now - heard_ > 1; }
    const Powers& powers() const { return powers_; }

    // ---- the copy
    /// It is awake from now on, or stands still again.
    void begins(double now);
    void ends(double now);
    bool leads() const { return leads_; }
    Law law;

    // ---- what the game does with it
    void touches(rep::EntityId, double now);
    /// The one in whom it is, before every step. kNoEntity: nobody.
    void is_in(rep::EntityId, double now);
    rep::EntityId in() const { return in_; }
    /// He has been touched since the last step. Asking forgets it.
    bool touched(rep::EntityId);
    /// The copy is what one sees, and not the picture in his hand.
    bool seen(double now) const { return leads_ && (in_ != rep::kNoEntity || now - last_touch_ < kStays); }
    /// It does nothing to him for a moment, because the stroke at his picture has counted.
    bool passes(rep::EntityId, double now) const;
    /// Once for each time: in his game a blade is in somebody, and here it is not any more, or never was.
    bool is_out(double now);

    /// `said`: the moment of his at which he has struck. `waited`: seconds since it was heard of.
    Stroke stroke(rep::EntityId whom, double said, double waited, double now);

private:
    struct Spared {
        rep::EntityId who;
        double until;
    };
    void spare(rep::EntityId, double now);

    rep::Track<Wish> track_;
    Wish wish_;
    Powers powers_;
    double heard_ = -1e9;          // our clock
    double newest_ = -1e300, last_word_ = 1e300;  // his
    double shown_ = -1e300;        // his moment of this frame
    struct {
        double from = 0, to = 0;
    } missed_;                     // his moments that stood_still() is about
    bool pulls_ = false, over_ = false;

    bool leads_ = false;
    double began_ = 0, ended_ = -1e300;           // his moments
    double began_here_ = 0, ended_here_ = -1e9;
    rep::EntityId in_ = rep::kNoEntity;
    std::vector<rep::EntityId> touched_;
    double last_touch_ = -1e9, last_in_ = -1e9, thinks_since_ = -1, told_ = -1e9;
    std::vector<Spared> spared_;
};

}  // namespace coop::led
