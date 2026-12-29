// What the tests of the mod share: a clock that only moves when told to, a folder that is empty at the
// start, and a log that is read instead of printed.
#pragma once

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

#include "base/log.hpp"
#include "game/panel/text.hpp"
#include "game/panel/view_model.hpp"
#include "il2/guard.hpp"
#include "testing.hpp"

namespace coop::mod {

struct TestClock {
    static inline double now = 0;
    explicit TestClock(double start = 1000) : before_(g_guard_clock) {
        now = start;
        g_guard_clock = [] { return now; };
    }
    ~TestClock() { g_guard_clock = before_; }

private:
    double (*before_)();
};

struct TestLog {
    struct Line {
        log::Level level;
        std::string text;
    };
    static inline std::vector<Line> lines;
    TestLog() {
        lines.clear();
        log::set_sink([](log::Level level, const char* text) { lines.push_back({level, text}); });
    }
    ~TestLog() { log::set_sink(nullptr); }

    static int count(std::string_view part) {
        int n = 0;
        for (const Line& line : lines) n += line.text.find(part) != std::string::npos;
        return n;
    }
};

/// An empty folder with the name of the test, below the folder the tests run in.
struct TestFolder {
    std::string path;
    explicit TestFolder(const std::string& name) : path("tmp/" + name) {
        std::filesystem::remove_all(path);
        std::filesystem::create_directories(path);
    }
    /// One that somebody else has made, as it is.
    struct AsItIs {};
    TestFolder(const std::string& of_path, AsItIs) : path(of_path) {}
    std::string operator/(const std::string& name) const { return path + "/" + name; }
};

/// A sentence for the player must be readable as a whole, where the panel and the messages show it.
inline void check_readable(const std::string& sentence) {
    using namespace panel;
    CHECK_MSG(!wrap(sentence, kRoom, kTitleFont, kMostTitleLines).ends_with("…"), "too long for the panel: %s", sentence.c_str());
    CHECK_MSG(width(sentence, 1) <= 40, "too long for a message: %s", sentence.c_str());
}

/// The thread of the log has its own time: is it so within three real seconds?
template <typename F> bool soon(F&& f) {
    for (int i = 0; i < 600; i++) {
        if (f()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return false;
}

inline std::string read_all(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}
inline void write_all(const std::string& path, const std::string& content) {
    std::filesystem::create_directories(std::filesystem::path(path).parent_path());
    std::ofstream(path, std::ios::binary) << content;
}

}  // namespace coop::mod
