// Short messages in front of the player's hand, one after the other: who has joined, where the host goes,
// what has gone wrong.
#pragma once

#include <deque>
#include <optional>
#include <string>

namespace coop::panel {

class Toasts {
public:
    /// Of a text, in parts of the size of its font: what is wider is cut. Some fifteen words.
    static constexpr float kTextRoom = 40;
    /// Seconds from when a text comes up until he has read it and has opened the panel, if it makes him want to.
    static constexpr double kRead = 6;
    /// So long the game shows a message: enough for a short one that he can do nothing about.
    static constexpr double kUp = 2;

    struct Toast {
        std::string title, text;
        friend bool operator==(const Toast&, const Toast&) = default;
    };

    /// Can be called at any time, also while nothing can be shown (a scene that loads).
    void push(std::string title, std::string text, double now);
    /// This one comes before all others, again and again until he has had the time to read it: true. Not as long as he has the panel open that he has opened
    /// since it came up. (Whoever has just joined has it open for that, and nobody waits until he closes it.) To be asked in every frame; whoever stops takes
    /// it back. `briefly`: it only has to have been up once, and the panel does not hold it up.
    bool has_read(std::string title, std::string text, bool panel_open, double now, bool briefly = false);
    /// The next one, to be shown now. Ask only when the last one is gone.
    std::optional<Toast> next(double now);
    /// The scene goes, and the message that is up goes with it. If there was no time to read it, it is the next one again.
    void scene_goes(double now);
    size_t waiting() const { return waiting_.size() + first_.has_value(); }
    /// The one that next() would give now, while one is waiting.
    const Toast& first(double now) const;

private:
    struct Waiting {
        Toast toast;
        double since;
    };
    struct First {
        Toast toast;
        double asked;    // last
        double time;     // that he needs for it
        double up = -1;  // since when he can read it
        bool was_open = false;  // the panel, and it is still
    };
    bool asks(double now) const;  // for first_, still
    bool comes_first(double now) const;  // it is his turn to be read, or still is
    std::optional<First> first_;
    std::deque<Waiting> waiting_;
    std::optional<Waiting> shown_;  // the last one
    double shown_at_ = 0;
};

}  // namespace coop::panel
