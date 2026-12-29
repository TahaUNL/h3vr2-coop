// The log of one start of the game as a file. It never becomes larger than its limit: the beginning is
// kept (versions, what is switched off, the first session), and of the rest the newest part.
//
// The game's thread only puts a line into memory. A thread of its own takes it to the disk and sleeps else: on a Quest that folder belongs to another process,
// and nobody can say how long it takes to answer. When it is too slow for all that is said, lines are left out and counted; the game never waits. What the disk
// refuses, because it is full, stays in memory and is tried again every second.
#pragma once

#include <atomic>
#include <memory>
#include <string>
#include <string_view>
#include <thread>

#include "base/log.hpp"
#include "base/types.hpp"

namespace coop::mod {

class LogFile {
public:
    struct Limits {
        int starts = 5;                      // the logs of so many starts are kept, this one included
        size_t beginning = 1 << 20;          // bytes of the first file
        size_t later = 3 << 19;              // of each of the two that are used in turn after it
        size_t all = 20 << 20;               // of all starts together
        size_t memory = 128 << 10;           // what can wait for the disk: four times what the busiest second has said so far
        bool (*disk)() = nullptr;            // before each write to it: a test makes it slow, or full (false)
    };
    /// Since the last time it was asked.
    struct Numbers {
        u64 lines = 0, bytes = 0, dropped = 0;
        int writes = 0, refused = 0;
        double slowest = 0;  // seconds of one write to the disk, on the thread of the log
    };

    LogFile();
    ~LogFile();

    /// Begins a new log in `folder` and removes the oldest ones. False: there is no log file this time.
    bool open(const std::string& folder, const Limits& limits);
    bool open(const std::string& folder) { return open(folder, Limits()); }
    /// There is a log file in this start.
    bool is_open() const { return thread_.joinable(); }
    /// … and the disk takes what is said. False: it has refused it again and again, and nobody knows whether it will ever take the rest.
    bool works() const { return is_open() && failures_ < kMostFailures; }
    const std::string& path() const { return path_; }

    /// An error goes to the disk at once, everything else with tick().
    void write(log::Level level, std::string_view line);
    /// Every frame: nothing waits longer than a second.
    void tick();
    /// Waits until all of it is on the disk, but no longer than half a second. Not for a frame.
    void flush();
    void close();

    Numbers numbers();

    /// For a signal handler: saves what waits, with nothing but system calls.
    void flush_in_a_crash() noexcept;

private:
    /// unload() comes on another thread. Whoever does not get the log within a moment does without it.
    class Hold;
    /// What the thread of the log sleeps on.
    struct Bell;

    void put_in(const char* text, size_t size);
    void ring();
    void live();       // the thread of the log
    void write_out();  // on it
    size_t put(const char* data, size_t size);
    bool begin(int part);
    bool open_part();
    void keep_within(const std::string& folder);

    Limits limits_;
    std::string path_;  // without the ending
    std::atomic<int> file_ = -1;

    // Whoever says something writes at head_, the thread of the log takes at tail_: neither waits for the other.
    std::unique_ptr<char[]> memory_;
    std::atomic<size_t> head_ = 0, tail_ = 0;  // bytes since the beginning
    std::atomic_flag busy_ = ATOMIC_FLAG_INIT;
    double started_ = 0, last_ring_ = 0;
    size_t new_head_ = 0;
    u64 dropped_told_ = 0;

    // of the thread of the log
    std::thread thread_;
    std::unique_ptr<Bell> bell_;
    std::atomic<bool> rung_ = false, ends_ = false;
    std::atomic_flag at_the_disk_ = ATOMIC_FLAG_INIT;  // the handler of a crash takes its place
    int part_ = 0;       // 0: the beginning; then 1, 2, 3 …, of which the last two are kept
    size_t written_ = 0;  // bytes of this part; 0: what an earlier part has left under this name goes
    static constexpr int kMostFailures = 5;
    std::atomic<int> failures_ = 0;  // the last so many times the disk has refused

    u64 lines_ = 0, bytes_ = 0;
    std::atomic<u64> dropped_ = 0;
    std::atomic<u32> writes_ = 0, refused_ = 0, slowest_us_ = 0;
    Numbers before_;
};

/// Keeps one message from filling the log. Lines that differ only in their numbers count as the same
/// message; of each a limited number passes in ten seconds, and what was left out is said once.
class LogFilter {
public:
    explicit LogFilter(int most = 20) : most_(most) {}
    void set_most(int most) { most_ = most; }

    /// May this line be written?
    bool pass(std::string_view line);
    /// To be called now and then, and written: "… 37 more like this: slow: items". Empty: nothing to say.
    std::string left_out();

private:
    static constexpr double kSeconds = 10;
    struct Message {
        u64 shape = 0;
        double since = 0;
        int count = 0;
        std::string example;
    };
    std::string finish(Message& m);

    static constexpr size_t kMessages = 64;
    Message messages_[kMessages];
    std::string unsaid_;
    int most_;
};

}  // namespace coop::mod
