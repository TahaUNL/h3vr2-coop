// The boundary of a feature. Everything the game calls in the mod (hooks, delegates, the frame) runs
// inside a guard: an error ends that piece of work, is logged and counted, and the game and the
// other features go on. Too many errors in a short time switch the feature off.
//
//     static coop::Feature doors{"doors"};
//     coop::guard(doors, "update", [&] { ... });
//
// Because nothing of the mod runs past it, it has the bolt too with which the whole mod is put to sleep.
#pragma once

#include <vector>

#include "base/mutation.hpp"
#include "base/types.hpp"

namespace coop {

struct Feature;

/// While it is shut only those run who are awake always: whoever plays alone has the plain game then
/// (docs/ARCHITECTURE.md, "Alone"). Nobody has to ask for it: guard() does. Main thread only.
struct Bolt {
    bool shut = false;
    int open_for = 0;  // calls for which it stands open: see Stir
    u64 passed = 0;    // how often somebody who sleeps has run although it was shut
    const Feature* asked = nullptr;  // it answers a question right now: see Stir
    bool holds() const { return shut && open_for == 0 && !COOP_MUT("the_bolt_is_open"); }
};
extern Bolt g_bolt;

/// Opens the bolt for the length of a call: to give something back, or to answer a question. Whoever is `asked` like that
/// only reads, and what it runs for its answer does not count as running past the bolt.
struct Stir {
    explicit Stir(const Feature* asked = nullptr) : before_(g_bolt.asked) { g_bolt.open_for++, g_bolt.asked = asked; }
    ~Stir() { g_bolt.open_for--, g_bolt.asked = before_; }
    Stir(const Stir&) = delete;
    Stir& operator=(const Stir&) = delete;

private:
    const Feature* before_;
};

struct Feature {
    enum class State : u8 { Off, On, Tripped };

    const char* name;
    State state = State::On;

    // Written by guard().
    u32 errors = 0;           // since the start
    char last_error[400] = "";  // one line; the rest, the stack of the game for example, is only in the log

    // The breaker: `trip_errors` errors within `trip_seconds` seconds switch the feature off.
    static constexpr u32 kMostErrors = 16;
    u32 trip_errors = 5;  // 1 to kMostErrors
    double trip_seconds = 10;

    /// See always_awake().
    bool awake_always = false;

    /// Does it act now? Not while it sleeps: whether it is switched off says `state`.
    bool on() const { return state == State::On && (awake_always || !g_bolt.holds()); }
    /// Switches the feature on (also after it tripped; the breaker starts anew) or off.
    void set_on(bool value);

    // Ring of the newest errors' times and how many there were since the feature was switched on.
    double error_times[kMostErrors] = {};
    u32 recent = 0;
};

/// A feature that the bolt does not stop. The list of these is held by a test (lab/mod), and so are their hooks: whoever
/// needs it says there why the game of somebody who plays alone is still that of the store.
Feature always_awake(const char* name, double trip_seconds = 10);
/// The names of all that were made like that, each once.
const std::vector<const char*>& names_of_the_awake();

/// What is running right now, for a crash report. Plain memory with fixed addresses: a signal
/// handler may read it. Both pointers are null while no guard is active. The texts are the ones
/// given to guard(), so they must stay valid while the guarded function runs (use literals).
struct Running {
    const char* volatile feature = nullptr;
    const char* volatile what = nullptr;
    const Running* volatile outer = nullptr;  // the guard around this one
};
extern Running g_running;

/// Called after an error was counted, and after a feature was tripped. They must not throw.
/// Without a callback the error goes to the log.
struct GuardCallbacks {
    void (*error)(Feature&, const char* what, const char* text) = nullptr;  // the whole text, in several lines
    void (*tripped)(Feature&) = nullptr;
};
extern GuardCallbacks g_guard_callbacks;

/// Seconds, monotonic; tests replace it.
extern double (*g_guard_clock)();

namespace detail {
struct RunningScope {
    RunningScope(const char* feature, const char* what);
    ~RunningScope();
    RunningScope(const RunningScope&) = delete;
    RunningScope& operator=(const RunningScope&) = delete;
    Running before;
};
/// Called in a catch block: finds out what was thrown and books it.
void guard_failed(Feature& feature, const char* what);
}  // namespace detail

/// Runs `fn` unless the feature is off. Returns true when it ran to the end.
template <class F>
bool guard(Feature& feature, const char* what, F&& fn) {
    if (!feature.on() && !COOP_MUT("off_feature_runs")) return false;
    if (g_bolt.shut && !feature.awake_always && g_bolt.asked != &feature) g_bolt.passed++;
    detail::RunningScope scope(feature.name, what);
    try {
        fn();
        return true;
    } catch (...) {
        detail::guard_failed(feature, what);
        return false;
    }
}

}  // namespace coop
