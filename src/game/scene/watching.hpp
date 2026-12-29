// Whoever is out until the next level goes about near somebody who lives, unseen. He walks as he likes, and is brought along when he is too far away or cannot get
// there (docs/SCENES.md, 4). Without the game.
#pragma once

#include <array>
#include <span>

#include "game/scene/clock.hpp"
#include "game/scene/port.hpp"

namespace coop::scene {

class Watching {
public:
    // Seconds.
    static constexpr double kBegins = 3;     // after his death. (Whoever comes back as one who is out: at once)
    static constexpr double kStays = 5;      // so long somebody may be on another floor or out of sight
    static constexpr double kPause = 2;      // between two times that he is brought along, but for a fall
    static constexpr double kLooksOut = 2;   // after the one whom he watches has died or gone, until he is with the next one
    static constexpr double kGivenUp = 5;    // of silence
    static constexpr double kAgain = 0.5;    // when there was no place beside him
    static constexpr double kFalls = 1.2;    // of the game's own time in the air; a jump takes 1.02
    static constexpr double kLook = 0.25;    // between two looks whether he sees him
    // Metres.
    static constexpr float kFar = 15, kFloor = 2.5f, kNear = 4, kNoMove = 1.5f;

    struct Situation {
        bool haunts = false;   // he is out, the level is played, and it is time
        bool unseen = false;   // he sees nothing yet, and waits for the first place
        double speed = 1;      // of the world
    };
    /// Once per frame.
    void update(const Clock&, const Situation&, Port&);
    void stop() { *this = {}; }

    bool haunts() const { return haunts_; }
    /// He has been put beside somebody, or need not be.
    bool settled() const { return settled_; }
    /// kNoPeer: nobody.
    rep::PeerId whom() const { return whom_; }

private:
    using Friend = Port::Friend;

    bool lives(const Friend& f) const { return f.lives && silent_[f.peer] < kGivenUp; }
    void choose(const Clock&, const Port::Haunt&, std::span<const Friend>);
    bool wants(const Clock&, const Port::Haunt&, const Friend&, Port&);
    void bring(const Clock&, const Port::Haunt&, const Friend*, bool falls, Port&);

    bool haunts_ = false, settled_ = false;
    rep::PeerId whom_ = rep::kNoPeer;
    bool chosen_ = false;     // … by himself, or because it was somebody else before: he is brought to him in any case, unless he sees him near him
    bool pressed_ = false;    // he is brought to him although he sees him
    double alone_since_ = -1;  // nobody of whom he watches; below 0: somebody
    std::array<double, size_t(rep::kMaxPeers)> silent_{};
    double other_floor_ = 0, no_sight_ = 0, in_the_air_ = 0;
    double looked_at_ = -1e9, brought_at_ = -1e9, try_at_ = 0;
    bool sees_ = true;
    Pose stood_;              // where he has stood last
    bool has_stood_ = false;
};

}  // namespace coop::scene
