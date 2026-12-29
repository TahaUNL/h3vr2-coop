// Where everybody stands while a challenge or a course runs, and how he gets there. The game has one place for one player:
// at the firing line of the range, in the start room of a course. The lobby is above it or far away, and only a jump leads
// there.
#pragma once

#include <functional>
#include <string>

#include "base/math.hpp"
#include "rep/types.hpp"

namespace coop::ranges {

/// `bay`: where the game puts the host, and the direction in which it lets him look.
Pose stand_of(rep::PeerId, const Pose& bay);
/// The game puts what a challenge gives out on the table of the host, at `stock`. This is the same place on the table of
/// another player.
Vec3 on_table_of(rep::PeerId, const Pose& bay, Vec3 stock);
/// In the start room of a course: the host in its middle, where the game puts him, the others beside him and behind him.
Pose course_stand_of(rep::PeerId, const Pose& bay);

/// In what state my player is.
enum class Body : u8 {
    Free,
    Busy,  // in a tube or a grinder, or the view is black for another reason
    Dead,
};

class RidePort {
public:
    virtual Body body() = 0;
    virtual Vec3 feet() = 0;
    /// The view goes black, or comes back, within kFade seconds.
    virtual void darken(bool dark) = 0;
    /// Player.Teleport.
    virtual void move_to(const Pose&) = 0;

protected:
    ~RidePort() = default;
};

/// What he reads.
class WordsPort {
public:
    /// The name of a challenge or a course for the player, in his language.
    virtual std::string title(std::string_view challenge) = 0;
    /// A short text in front of him.
    virtual void say(const std::string& title, const std::string& text) = 0;

protected:
    ~WordsPort() = default;
};

/// Takes my player to a place as the game does it with the host: black, jump, sight.
class Ride {
public:
    static constexpr double kFade = 0.25;
    static constexpr float kThereAlready = 3;  // metres

    explicit Ride(RidePort& port) : port_(port) {}

    /// As soon as he is free. Not when he stands there already.
    void to(const Pose& place) {
        place_ = place;
        wanted_ = true;
    }
    /// The same with work in between, as soon as he is free: once nothing can be seen any more `work(now)` runs once per frame until it
    /// says true. It moves him itself.
    void through(std::function<bool(double)> work) {
        work_ = std::move(work);
        wanted_ = false;
    }
    void update(double now);
    /// Whatever is under way ends here.
    void cancel();
    /// The same when the scene has gone, and with it the black.
    void forget() {
        wanted_ = dark_ = false;
        work_ = nullptr;
    }
    bool under_way() const { return wanted_ || dark_ || work_; }

private:
    RidePort& port_;
    Pose place_;
    std::function<bool(double)> work_;
    bool wanted_ = false, dark_ = false;
    double dark_at_ = 0;
};

}  // namespace coop::ranges
