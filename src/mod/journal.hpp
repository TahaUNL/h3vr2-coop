// What went on in the last run of the game. A crash in native code cannot be caught, but it can be written
// down: into a small file that lies in memory (mapped), so that it is on the disk whatever happens to the
// process. The next start reads who was at work and leaves him off.
//
// The rule: a feature that was at work in a crash stays off once. If the next run in which it is on
// crashes in it again, it stays off until the player switches it on. But the first time after minutes of
// play it goes on: without it the next evening would be spoilt, and hardly anything crashes twice that has
// worked for so long. A run in which it was on, with a session of some length and without such a crash,
// makes it as good as new, and so does an hour of play before the next one. A process that Android ends is
// no crash. Another version of the mod or the game starts with a clean sheet.
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/types.hpp"

namespace coop::mod {

struct JournalPage;

class Journal {
public:
    struct Crash {
        std::string feature;  // the innermost guard. Empty: none, or it was on another thread
        std::string what;
        std::string around;   // the guard around it
        std::string cause;    // "signal 11 at 0x10 in libil2cpp.so+0x1234568"
        std::vector<std::string> stack;
        double after = 0;     // seconds since the start of that run

        std::string text() const;
    };
    enum class Verdict : u8 {
        Run,
        OffOnce,
        Off,
        GoesOn,  // it has crashed the last run, after a time in which all was well, and runs all the same
    };

    Journal() = default;
    ~Journal();
    Journal(const Journal&) = delete;
    Journal& operator=(const Journal&) = delete;

    /// Reads what the last run has left and begins this one. False: the file cannot be used; then nothing
    /// is known about the last run and the next one will know nothing about this.
    bool open(const std::string& path, u64 identity);
    /// From now on crashes are written down. `then`: see crash.hpp.
    void watch(void (*then)());

    const std::optional<Crash>& last_crash() const { return crash_; }
    /// Who was at work when the last run ended without a crash and without a goodbye: it may have hung there.
    const std::string& last_at_work() const { return hung_; }
    Verdict verdict(std::string_view feature) const;
    /// It has crashed a run of this build, and no good one of its own since. For who is left out for good after the first time, and not only once.
    bool has_crashed(std::string_view feature) const;

    /// This feature is on in this run. Returns its number for at_work().
    u32 runs(std::string_view feature);
    /// The player has switched it on, whatever it did before.
    u32 forgive(std::string_view feature);
    /// A session has lasted long enough to say that everything that is on can run.
    void proven();
    /// So many seconds more of play. Time in which the machine stood still is none.
    void played(double seconds);
    /// A game with others begins or ends for good: what crashes now crashes at the beginning of something.
    void begins_anew();

    /// Where the number of the feature at work is noted down; 0: nobody.
    volatile u32* at_work();
    /// Every frame. True when a crash was written down that did not end the process: it counts no longer.
    bool alive();
    /// The game is ending. What happens from now on is no crash of ours.
    void closed();
    /// It has not ended after all.
    void goes_on();

private:
    struct Record;
    Record* find(std::string_view feature, bool add);
    void read_last(u64 identity);

    JournalPage* page_ = nullptr;
    bool mapped_ = false;
    void* handle_ = nullptr;  // of the mapping, on Windows
    double started_ = 0;
    void (*then_)() = nullptr;
    std::optional<Crash> crash_;
    std::string hung_;
};

}  // namespace coop::mod
