// How busy the headset is, for the log: once a second it is asked, and every ten seconds a line says the middle and the highest of its answers, and how the
// frames came by the mod's own clock. It is only read. What it does not say is left out (docs/MOD.md, 7).
#pragma once

#include <array>
#include <functional>
#include <optional>
#include <string>
#include <utility>

#include "base/mutation.hpp"
#include "base/types.hpp"

namespace coop::mod {

/// Who is asked. Each may be missing, and each may throw.
struct Headset {
    /// By the numbers that the library of the headset has for them (OVRPlugin.PerfMetrics). Times are in seconds, shares from 0 to 1.
    enum class Asked : i32 { AppCpu = 0, AppGpu = 1, Dropped = 5, Gpu = 7, Cpu = 8, BusiestCore = 9 };
    std::function<bool(Asked)> knows;
    // What the library has not got in the last picture is null, or 0: it clears all of them before each one, and has no word for "none".
    std::function<std::optional<float>(Asked)> number;
    std::function<std::optional<i32>(Asked)> count;  // Dropped: all since the headset has begun to count
    // In MHz. The library has no such numbers here; the system has a file for each.
    std::function<std::optional<float>()> cpu_clock, gpu_clock;
};

class Gauge {
public:
    explicit Gauge(Headset headset = {}) : headset_(std::move(headset)) {}

    /// What comes is something else: another scene, or somebody has come or gone. What has not been told is forgotten.
    void begin();
    /// At the start of a frame: how many seconds the last one took. `dark`: nobody has seen it, and a load takes as long as it takes.
    void frame(double took, bool dark);

    /// Not right behind a beginning or a dark: what it says then is still of what was before.
    bool due(double now) const { return now >= next_ && (seen_ >= kSettled || COOP_MUT("asks_right_behind_the_dark")); }
    /// Asks it. Not null: what the log has to say about it. Whoever does not know the numbers, throws or says what is none is not asked again; whoever knows
    /// them and says nothing is asked more rarely.
    const char* ask(double now);

    /// Since begin() or the last line. Empty: nobody has seen kShortest yet, and it comes with the next one.
    std::string line();

    static constexpr double kEvery = 1;
    static constexpr double kSettled = 0.9;
    static constexpr double kShortest = 5;     // so that a line can be laid beside another
    static constexpr int kPatience = 10;       // questions without an answer
    static constexpr double kLate = 1.5 / 72;  // the game has 72 pictures in a second: one of them was shown twice
    static constexpr double kNobody = 5;       // seconds without a frame: nobody has it on

private:
    enum Row { CpuClock, Cpu, Core, GpuClock, Gpu, AppCpu, AppGpu, kRows };
    struct Said {
        std::array<float, 16> of;
        size_t count = 0;
    };

    void forget();
    void note(Row row, float value);
    void ask_the_system();
    const char* ask_the_library();
    std::string said(Row row, int decimals, const char* unit);

    Headset headset_;
    enum class Library : u8 { Unasked, Speaks, Silent } library_ = Library::Unasked;
    u64 knows_ = 0;  // a bit for each Asked
    double next_ = 0;
    double seen_ = 0;           // seconds since a beginning, or since the last dark
    int silent_ = 0, rest_ = 0;  // questions in a row to which it had no answer, and how many are left out now
    std::array<Said, kRows> said_;
    std::optional<i32> count_;    // of its last answer, for as long as somebody has seen everything since
    std::optional<i64> dropped_;  // for the line
    int frames_ = 0, late_ = 0;
    double seconds_ = 0, longest_ = 0;
};

}  // namespace coop::mod
