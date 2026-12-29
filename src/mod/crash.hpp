// The moment of a crash: a handler that writes down what was at work and then hands the crash on to
// whoever handled it before (Unity, Android). crash_posix.cpp is the one of the headset;
// crash_windows.cpp does the same for the tests.
#pragma once

#include "base/types.hpp"

namespace coop::mod {

/// Plain memory of a fixed shape: it lies in a file that outlives the process.
struct CrashRecord {
    static constexpr u32 kHappened = 0xDEADC0DE;
    static constexpr int kMostFrames = 24, kMostModules = 8;

    u32 happened;     // kHappened: the rest is filled in
    u32 our_thread;   // 1: on the thread on which all guards run, so the names say who it was
    i32 signal;       // Windows: the exception code
    i32 code;         // si_code
    u64 address;      // that could not be read or written
    u64 pc;
    char feature[32];  // the innermost guard. Empty: none
    char what[96];
    char around[128];  // the guard around it, "feature: what"

    /// Addresses in the code of `modules` that lay on the stack behind a call, the innermost first. Most
    /// are the way to the crash; some are left over from earlier calls.
    u32 frames;
    u32 reserved;
    u64 stack[kMostFrames];

    /// Filled in by catch_crashes(): where the interesting libraries are in this process.
    struct Module {
        char name[40];
        u64 base, code_begin, code_end;
    } modules[kMostModules];
};

/// From now on a crash of this process fills `record`, once, then calls `then` (which may do only what a
/// signal handler may), and goes on to the handler that was there before. To be called on the thread on
/// which all guards run. Both must stay valid for as long as the process lives. May be called again, for a
/// process that has survived.
void catch_crashes(CrashRecord* record, void (*then)());

/// What happens from now on is not written down any more: the game is ending.
void ignore_crashes();

}  // namespace coop::mod
