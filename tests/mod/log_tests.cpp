// The log file: how many are kept, how large they become, what is on the disk when; and the filter against
// messages that come too often.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <thread>

#if !defined(_WIN32)
#include <sys/resource.h>

#include <csignal>
#endif

#include "helpers.hpp"
#include "mod/files.hpp"
#include "mod/log_file.hpp"

using namespace coop;
using namespace coop::mod;
using log::Level;

namespace {

size_t folder_size(const std::string& folder) {
    size_t size = 0;
    for (const files::Numbered& n : files::numbered(folder)) size += size_t(std::filesystem::file_size(folder + "/" + n.name));
    return size;
}

/// The file as soon as it ends with this, or as it is after two seconds: another thread writes it.
std::string comes(const std::string& path, std::string_view end) {
    std::string all;
    for (int i = 0; i < 200 && !(all = read_all(path)).ends_with(end); i++) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    return all;
}

std::atomic<bool> g_shut = false;

}  // namespace

TEST(Log_LinesReachTheDiskWithinASecond) {
    TestClock clock;
    TestFolder folder("log-lines");
    LogFile file;
    CHECK(!file.is_open());
    file.write(Level::Info, "before the start");
    REQUIRE(file.open(folder / "logs"));
    const std::string path = file.path() + ".log";
    file.write(Level::Info, "first");
    TestClock::now += 0.5;
    file.tick();
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK(read_all(path).empty());
    TestClock::now += 0.6;
    file.tick();
    CHECK_EQ(comes(path, "first\n"), std::string("    0.000 I first\n"));
    file.write(Level::Debug, "second");
    file.write(Level::Error, "third");  // may be the last one before a crash, and nobody has to call tick() for it
    CHECK_EQ(comes(path, "third\n"), std::string("    0.000 I first\n    1.100 D second\n    1.100 E third\n"));
    file.write(Level::Warn, "fourth");
    file.flush_in_a_crash();
    CHECK(read_all(path).ends_with("    1.100 W fourth\n"));
    file.write(Level::Info, "fifth");
    file.flush();
    CHECK(read_all(path).ends_with("fourth\n    1.100 I fifth\n"));
    file.write(Level::Info, "sixth");
    file.close();
    CHECK(read_all(path).ends_with("fifth\n    1.100 I sixth\n"));
}

/// The storage can take as long as it wants: whoever says something never waits for it, and what does not fit is counted.
TEST(Log_ASlowDiskHoldsNobodyUp) {
    TestClock clock;
    TestFolder folder("log-slow");
    g_shut = true;
    LogFile file;
    LogFile::Limits limits;
    limits.disk = [] {
        while (g_shut) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        return true;
    };
    REQUIRE(file.open(folder.path, limits));
    std::thread opener([] {
        std::this_thread::sleep_for(std::chrono::milliseconds(700));
        g_shut = false;
    });
    const auto begin = std::chrono::steady_clock::now();
    constexpr int kLines = 5000;
    const std::string line(90, 'x');
    for (int i = 0; i < kLines; i++) {
        file.write(i % 100 ? Level::Info : Level::Error, line);
        TestClock::now += 0.01;
        file.tick();
    }
    const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
    CHECK_MSG(took < 0.5, "%.3f s", took);
    opener.join();
    file.flush();
    file.tick();
    file.flush();
    const std::string all = read_all(file.path() + ".log");
    const LogFile::Numbers n = file.numbers();
    CHECK_MSG(n.dropped > 0 && n.lines + n.dropped == u64(kLines) + 1, "%d said, %d dropped", int(n.lines), int(n.dropped));
    CHECK_EQ(int(std::count(all.begin(), all.end(), '\n')), int(n.lines));
    CHECK(all.find("W log: " + std::to_string(n.dropped) + " lines are missing here, the disk was too slow or full\n") != all.npos);
    CHECK_MSG(n.slowest > 0.3 && n.bytes == all.size(), "%.3f s, %d bytes", n.slowest, int(n.bytes));
    const LogFile::Numbers after = file.numbers();
    CHECK(after.lines == 0 && after.dropped == 0 && after.writes == 0 && after.slowest == 0);
}

/// Whatever the disk refuses waits in memory, and stands in the file as soon as there is room again; what has found no room in the memory either is counted.
TEST(Log_AFullDisk) {
    TestClock clock;
    TestFolder folder("log-full");
    g_shut = false;
    LogFile file;
    LogFile::Limits limits;
    limits.memory = 2000;
    limits.disk = [] { return !g_shut; };
    REQUIRE(file.open(folder.path, limits));
    LogFile::Numbers n;
    const auto adds_up = [&] {
        const LogFile::Numbers more = file.numbers();
        n.lines += more.lines, n.dropped += more.dropped, n.writes += more.writes, n.refused += more.refused;
        return n.writes;
    };
    /// … and the thread of the log has been at the disk.
    const auto a_second = [&] {
        const int before = adds_up();
        TestClock::now += 1.1;
        file.tick();
        CHECK(soon([&] { return adds_up() > before; }));
    };
    file.write(Level::Info, "before");
    file.flush();
    g_shut = true;
    for (int i = 0; i < 3; i++) file.write(i ? Level::Info : Level::Error, "waits " + std::to_string(i)), a_second();
    CHECK(file.works() && read_all(file.path() + ".log").ends_with("before\n"));
    g_shut = false;
    a_second();
    const std::string all = comes(file.path() + ".log", "waits 2\n");
    CHECK_MSG(all.ends_with("    0.000 E waits 0\n    1.100 I waits 1\n    2.200 I waits 2\n"), "%s", all.c_str());
    CHECK_MSG(n.lines == 4 && n.dropped == 0 && n.refused >= 3, "%d lines, %d dropped, %d refused", int(n.lines), int(n.dropped), n.refused);

    // For longer: whoever asks hears of it, and it goes on by itself.
    g_shut = true;
    for (int i = 0; i < 100; i++) file.write(Level::Info, "many " + std::to_string(i) + std::string(40, 'x'));
    for (int i = 0; i < 6; i++) a_second();
    CHECK(file.is_open() && soon([&] { return !file.works(); }));
    const auto begin = std::chrono::steady_clock::now();
    file.flush();
    CHECK(std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count() < 0.3);  // nobody waits at the end for what does not come
    g_shut = false;
    a_second();
    CHECK(soon([&] { return file.works(); }));
    a_second();  // now it says what is missing
    file.write(Level::Info, "after");
    file.close();
    adds_up();
    const std::string later = read_all(file.path() + ".log");
    CHECK_MSG(n.dropped > 50 && later.starts_with(all) && later.find("I many 0x") != later.npos && later.ends_with("I after\n"), "%d dropped\n%s", int(n.dropped), later.c_str());
    CHECK(later.find("W log: " + std::to_string(n.dropped) + " lines are missing here") != later.npos);
    CHECK_EQ(int(std::count(later.begin(), later.end(), '\n')), int(n.lines));
}

#if !defined(_WIN32)
/// The same with a limit of the system: a write can take a part of a line, and the rest comes later.
TEST(Log_ADiskWithoutRoom) {
    std::signal(SIGXFSZ, SIG_IGN);
    const auto room = [](rlim_t bytes) {
        rlimit limit{};
        getrlimit(RLIMIT_FSIZE, &limit);
        limit.rlim_cur = bytes;
        setrlimit(RLIMIT_FSIZE, &limit);
    };
    TestClock clock;
    TestFolder folder("log-no-room");
    LogFile file;
    REQUIRE(file.open(folder.path));
    std::string all;
    const auto says = [&](const std::string& line) {
        char text[100];
        std::snprintf(text, sizeof text, "%9.3f I %s\n", TestClock::now - 1000, line.c_str());
        all += text;
        file.write(Level::Info, line);
        TestClock::now += 1.1;
        file.tick();
        CHECK(soon([&] { return file.numbers().writes > 0; }));
    };
    says("before");
    comes(file.path() + ".log", "before\n");
    room(std::filesystem::file_size(file.path() + ".log") + 25);
    for (int i = 0; i < 9; i++) says("waits " + std::to_string(i));
    CHECK(soon([&] { return !file.works(); }));
    std::filesystem::remove(file.path() + ".log");  // and now it is gone as well
    room(RLIM_INFINITY);
    says("after");
    file.close();
    const std::string there = read_all(file.path() + ".log");
    CHECK_MSG(there.size() > 100 && all.ends_with(there), "%s", there.c_str());
}
#endif

/// The game crashes while the thread of the log stands at the disk: whatever was said is there all the same.
TEST(Log_ACrashWhileTheDiskIsBusy) {
    TestClock clock;
    TestFolder folder("log-crash");
    g_shut = true;
    LogFile file;
    LogFile::Limits limits;
    limits.disk = [] {
        while (g_shut) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        return true;
    };
    REQUIRE(file.open(folder.path, limits));
    file.write(Level::Error, "one");
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    file.write(Level::Info, "two");
    file.flush_in_a_crash();
    const std::string all = read_all(file.path() + ".log");
    CHECK_MSG(all.find("E one\n") != all.npos && all.ends_with("I two\n"), "%s", all.c_str());
    g_shut = false;
    file.close();
}

TEST(Log_OlderOnesThatAreTooLarge) {
    TestClock clock;
    TestFolder folder("log-large");
    LogFile::Limits limits;
    limits.beginning = 1000, limits.later = 1000, limits.all = 10000;
    for (const char* name : {"0001_x.log", "0002_x.log", "0002_xa.log", "0003_x.log", "0004_x.log"}) write_all(folder / name, std::string(2400, 'x'));
    LogFile file;
    REQUIRE(file.open(folder.path, limits));  // 3000 for this one, and 2400 for each of 4 and 3: for both files of 2 there is no room
    std::vector<u32> left;
    for (const files::Numbered& n : files::numbered(folder.path)) left.push_back(n.number);
    CHECK((left == std::vector<u32>{3, 4, 5}));
    const LogFile::Limits usual;
    CHECK(usual.all <= 20 << 20 && usual.starts * (usual.beginning + 2 * usual.later) <= usual.all);
}

TEST(Log_FiveStartsAreKept) {
    TestClock clock;
    TestFolder folder("log-starts");
    write_all(folder / "logs/notes.txt", "mine");
    for (int start = 0; start < 8; start++) {
        LogFile file;
        REQUIRE(file.open(folder / "logs"));
        file.write(Level::Error, "start " + std::to_string(start));
    }
    const std::vector<files::Numbered> left = files::numbered(folder / "logs");
    REQUIRE(left.size() == 5);
    CHECK(left.front().number == 4 && left.back().number == 8);
    CHECK(read_all(folder / "logs/" + left.back().name).ends_with("start 7\n"));
    CHECK_EQ(read_all(folder / "logs/notes.txt"), std::string("mine"));
}

TEST(Log_KeepsTheBeginningAndTheEnd) {
    TestClock clock;
    TestFolder folder("log-limit");
    LogFile file;
    LogFile::Limits limits;
    limits.beginning = 4000, limits.later = 6000, limits.memory = 1000;
    REQUIRE(file.open(folder.path, limits));
    for (int i = 0; i < 5000; i++) {
        file.write(Level::Info, "line " + std::to_string(i));
        if (i % 40 == 39) file.flush();  // before there is no room for more
    }
    file.close();
    CHECK_MSG(folder_size(folder.path) <= 16000, "%d bytes", int(folder_size(folder.path)));
    CHECK_EQ(files::numbered(folder.path).size(), size_t(3));
    CHECK(read_all(file.path() + ".log").starts_with("    0.000 I line 0\n"));
    const std::string a = read_all(file.path() + "a.log"), b = read_all(file.path() + "b.log");
    const bool a_is_newer = a.find("line 4999\n") != a.npos;
    CHECK(a_is_newer || b.find("line 4999\n") != b.npos);
    // The two last parts follow on each other without a gap.
    const std::string end = a_is_newer ? b + a : a + b;
    int next = -1;
    for (size_t at = end.find("line "); at != end.npos; at = end.find("line ", at + 1)) {
        const int number = std::atoi(end.c_str() + at + 5);
        if (next >= 0) CHECK_EQ(number, next);
        next = number + 1;
    }
    CHECK_EQ(next, 5000);
    CHECK_MSG(end.size() > 6000, "%d bytes of the end are left", int(end.size()));
    // The next start counts the three files as one.
    for (int i = 0; i < 4; i++) REQUIRE(file.open(folder.path, limits));
    CHECK_EQ(files::numbered(folder.path).size(), size_t(3 + 4));
    REQUIRE(file.open(folder.path, limits));
    CHECK_EQ(files::numbered(folder.path).size(), size_t(5));
}

/// The memory in which lines wait is a ring: a line can begin at its end and go on at its beginning.
TEST(Log_LinesGoRoundTheMemory) {
    TestClock clock;
    TestFolder folder("log-ring");
    LogFile file;
    LogFile::Limits limits;
    limits.memory = 100;
    REQUIRE(file.open(folder.path, limits));
    std::string all;
    for (int i = 0; i < 60; i++) {
        const std::string line(size_t(i), char('A' + i % 26));
        file.write(Level::Info, line);
        file.flush();
        all += "    0.000 I " + line + "\n";
    }
    file.write(Level::Info, std::string(500, 'x'));  // longer than all of it
    file.close();
    CHECK_EQ(read_all(file.path() + ".log"), all);
    CHECK_EQ(int(file.numbers().dropped), 1);
}

TEST(Log_WithoutAFolderNothingHappens) {
    TestClock clock;
    TestFolder folder("log-nowhere");
    write_all(folder / "file", "not a folder");
    LogFile file;
    CHECK(!file.open(folder / "file/logs"));
    file.write(Level::Error, "x");
    file.tick();
    file.flush();
    file.flush_in_a_crash();
    file.close();
}

TEST(LogFilter_OneMessageCannotFillTheLog) {
    TestClock clock;
    LogFilter filter;
    int passed = 0, others = 0;
    for (int i = 0; i < 1000; i++) {
        passed += filter.pass("slow: items: update took " + std::to_string(4 + i * 0.01) + " ms");
        if (i % 100 == 0) others += filter.pass("round " + std::to_string(i) + " was picked up");
        TestClock::now += 0.005;
    }
    CHECK_EQ(passed, 20);
    CHECK_EQ(others, 10);
    CHECK_EQ(filter.left_out(), std::string());  // the ten seconds are not over
    TestClock::now += 6;
    const std::string note = filter.left_out();
    CHECK_MSG(note.starts_with("… 980 more like this: slow: items: update took 4.2"), "%s", note.c_str());
    CHECK_EQ(filter.left_out(), std::string());
    CHECK(filter.pass("slow: items: update took 9 ms"));
}

TEST(LogFilter_SaysWhatItLeftOutWhenItGoesOn) {
    TestClock clock;
    LogFilter filter(2);
    for (int i = 0; i < 5; i++) filter.pass("x 1");
    TestClock::now += 11;
    CHECK(filter.pass("x 2"));  // a new count has begun before anybody asked
    CHECK_EQ(filter.left_out(), std::string("… 3 more like this: x 1"));
    CHECK(filter.pass("x 3") && !filter.pass("x 4"));
}
