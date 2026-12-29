// Small things that every file of this folder needs. The game's classes and the layer come before all other headers:
// they do not get along with the namespace coop::game.
#pragma once

#include <exception>

#include "gen/Footlong/EventTracker.hpp"
#include "gen/Footlong/EventTracker_ParameterEvent.hpp"
#include "gen/Footlong/Singleton_1.hpp"
#include "il2/fast.hpp"
#include "il2/il2.hpp"

#include "base/log.hpp"

namespace coop::world::glue {

/// A singleton of the game, if it is there. Its own property searches the scene when it is not, and then remembers for
/// good that there is none.
template <class T>
T* standing() {
    T* one = ::game::Singleton_1<T*>::_instance();
    return il2::alive(one) ? one : nullptr;
}

/// What of this feature works without the rest. Each part has a guard of its own: a mistake that comes again and again
/// in one of them switches off this one, and the others go on.
struct Part {
    const char* title;
    Feature feature{"world"};  // the same name for all: after a crash the mod looks for the feature by it
    bool told = false;
};

struct Parts {
    Part things{"doors, locks, lasers and what can break"};
    Part hands{"levers and crates"};
    Part alarm{"the alarm"};
    Part beams{"the beams that slide"};
    Part gate{"the gate in front of the exits"};
    Part machines{"slots, buttons, beams and the machines of each player"};
    Part stock{"the common stock of meat, metal and mustard"};
    Part screens{"the screens that show the common stock"};
    Part vending{"the common app, lid and tray of the vending machines"};
    Part uploads{"what others upload"};
    Part presses{"the screens that take no presses for a moment"};
    Part shutters{"the shutters of the stash"};

    Parts() {
        // One call for each of many things: a few that fail must not take the others along.
        things.feature.trip_errors = hands.feature.trip_errors = stock.feature.trip_errors = screens.feature.trip_errors = vending.feature.trip_errors = Feature::kMostErrors;
        presses.feature.trip_seconds = -1;  // what it gives back it gives back whatever has happened
    }
    template <class F>
    void each(F&& f) {
        for (Part* p : {&things, &hands, &alarm, &beams, &gate, &machines, &stock, &screens, &vending, &uploads, &presses, &shutters}) f(*p);
    }
    /// Says once which part has given up.
    void look() {
        each([](Part& p) {
            if (p.feature.state != Feature::State::Tripped || p.told) return;
            p.told = true;
            COOP_ERROR("world: %s: given up until the next scene. The last error: %s", p.title, p.feature.last_error);
        });
    }
    /// Another scene: whatever has failed may work in this one.
    void start_anew() {
        each([](Part& p) {
            if (p.feature.state == Feature::State::Tripped) p.feature.set_on(true);
            p.told = false;
        });
    }
};

/// Runs `f` in the guard of a part. False: it has failed, or the part is off.
template <class F>
bool run(Part& part, const char* what, F&& f) {
    return guard(part.feature, what, f);
}

/// The game tells its statistics what it does, in some places with a copy of EventTracker.Track that no hook can see
/// (SecCardSlot.AcceptCard). While this lives nobody listens, so that what others have done is not counted here.
class Uncounted {
public:
    explicit Uncounted(bool wanted) {
        if (!wanted) return;
        ::game::EventTracker* tracker = standing<::game::EventTracker>();
        if (!tracker || !tracker->OnEventTracked().get()) return;
        tracker_ = tracker;
        listeners_ = tracker->OnEventTracked().get();
        tracker->OnEventTracked() = nullptr;
    }
    ~Uncounted() {
        if (tracker_) tracker_->OnEventTracked() = listeners_;
    }
    Uncounted(const Uncounted&) = delete;
    Uncounted& operator=(const Uncounted&) = delete;

private:
    // Both are on the stack for the length of one call, where the collector sees them.
    ::game::EventTracker* tracker_ = nullptr;
    ::game::EventTracker_ParameterEvent* listeners_ = nullptr;
};

}  // namespace coop::world::glue
