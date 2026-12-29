#include "mod/log_file.hpp"

#include <fcntl.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <system_error>

#include "base/hash.hpp"
#include "base/mutation.hpp"
#include "mod/clock.hpp"
#include "mod/files.hpp"

#if defined(_WIN32)
#include <io.h>
#include <sys/stat.h>

#include <semaphore>
#else
#include <pthread.h>
#include <sched.h>
#include <semaphore.h>
#include <sys/resource.h>
#include <time.h>
#include <unistd.h>

#include <cerrno>
#endif

namespace coop::mod {

namespace {

constexpr double kFlushEvery = 1;
constexpr int kLongestWait = 500;  // ms, at the end

#if defined(_WIN32)
int open_file(const std::string& path, bool anew) { return _open(path.c_str(), _O_WRONLY | _O_CREAT | (anew ? _O_TRUNC : _O_APPEND) | _O_BINARY, _S_IREAD | _S_IWRITE); }
long long put_some(int file, const char* data, size_t size) { return _write(file, data, unsigned(size)); }
void shut(int file) { _close(file); }
void a_moment() { std::this_thread::sleep_for(std::chrono::milliseconds(1)); }
void stay_behind_the_game() {}
#else
int open_file(const std::string& path, bool anew) { return ::open(path.c_str(), O_WRONLY | O_CREAT | (anew ? O_TRUNC : O_APPEND) | O_CLOEXEC, 0664); }
long long put_some(int file, const char* data, size_t size) {
    ssize_t n;
    do n = ::write(file, data, size);
    while (n < 0 && errno == EINTR);
    return n;
}
void shut(int file) { ::close(file); }
void a_moment() {
    const timespec moment{0, 1'000'000};
    nanosleep(&moment, nullptr);
}

}  // namespace
}  // namespace coop::mod

// The lab has none of these; a weak one that is not there is null.
extern "C" {
int sched_setscheduler(pid_t, int, const sched_param*) __attribute__((weak));
int setpriority(int, id_t, int) __attribute__((weak));
int sched_setaffinity(pid_t, size_t, const cpu_set_t*) __attribute__((weak));
}

namespace coop::mod {
namespace {

/// It has got the order, the priority and the processors of the game's thread, and must never take its turn: an ordinary thread that comes after all others, on any
/// processor. Where the system says no the log works all the same.
void stay_behind_the_game() {
    constexpr int kBehind = 10;  // Android's own word for what works in the background
    pthread_setname_np(pthread_self(), "coop log");
    if (sched_setscheduler) {
        const sched_param ordinary{};
        sched_setscheduler(0, SCHED_OTHER, &ordinary);
    }
    if (setpriority) setpriority(PRIO_PROCESS, 0, kBehind);
    if (sched_setaffinity) {
        cpu_set_t all;
        std::memset(&all, 0xFF, sizeof all);
        sched_setaffinity(0, sizeof all, &all);
    }
}
#endif

/// How much of it the disk has taken. Also in the handler of a crash.
size_t put_all(int file, const char* data, size_t size) {
    size_t done = 0;
    while (done < size) {
        const long long n = put_some(file, data + done, size - done);
        if (n <= 0) break;
        done += size_t(n);
    }
    return done;
}

double real_seconds() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

}  // namespace

#if defined(_WIN32)
struct LogFile::Bell {
    std::counting_semaphore<> sleep{0};
    void ring() { sleep.release(); }
    void wait() { sleep.acquire(); }
};
#else
struct LogFile::Bell {
    sem_t sleep;
    Bell() { sem_init(&sleep, 0, 0); }
    ~Bell() { sem_destroy(&sleep); }
    void ring() { sem_post(&sleep); }
    void wait() {
        while (sem_wait(&sleep) != 0 && errno == EINTR) {}
    }
};
#endif

class LogFile::Hold {
public:
    explicit Hold(LogFile& log) : log_(log) {
        for (int i = 0; i < 2000 && !mine_; i++) {
            mine_ = !log_.busy_.test_and_set(std::memory_order_acquire);
            if (!mine_) std::this_thread::yield();
        }
    }
    ~Hold() {
        if (mine_) log_.busy_.clear(std::memory_order_release);
    }
    explicit operator bool() const { return mine_; }

private:
    LogFile& log_;
    bool mine_ = false;
};

LogFile::LogFile() = default;
LogFile::~LogFile() { close(); }

bool LogFile::open(const std::string& folder, const Limits& limits) {
    close();
    limits_ = limits;
    if (!files::make_folder(folder)) return false;
    path_ = folder + "/" + files::next_name(folder);
    memory_ = std::make_unique<char[]>(limits.memory);
    head_ = tail_ = new_head_ = 0;
    failures_ = 0;
    started_ = last_ring_ = seconds();
    if (!begin(0)) return false;
    files::keep_newest(folder, limits.starts);
    keep_within(folder);
    ends_ = rung_ = false;
    bell_ = std::make_unique<Bell>();
    try {
        thread_ = std::thread([this] { live(); });
    } catch (const std::system_error&) {  // no room for one more: then there is no file, and Android's log has it
        shut(file_.exchange(-1));
        return false;
    }
    return true;
}

/// The logs of an older version can be larger than all of them may be. Of a start all files stay, or none.
void LogFile::keep_within(const std::string& folder) {
    const std::vector<files::Numbered> all = files::numbered(folder);
    size_t sum = limits_.beginning + 2 * limits_.later;  // what this one can become
    bool full = false;
    for (size_t end = all.size(); end > 0;) {
        size_t begin = end;
        while (begin > 0 && all[begin - 1].number == all[end - 1].number) begin--;
        for (size_t i = begin; i < end && end < all.size(); i++) {
            std::error_code error;
            const auto size = std::filesystem::file_size(folder + "/" + all[i].name, error);
            sum += error ? 0 : size_t(size);
        }
        full |= sum > limits_.all && !COOP_MUT("old_logs_stay_large");
        for (size_t i = begin; i < end && full && end < all.size(); i++) files::remove(folder + "/" + all[i].name);
        end = begin;
    }
}

bool LogFile::begin(int part) {
    part_ = part;
    written_ = 0;
    return open_part();
}

bool LogFile::open_part() {
    if (const int old = file_.exchange(-1); old >= 0) shut(old);
    // The parts after the beginning take turns: a, b, a, b …
    file_ = open_file(path_ + (part_ == 0 ? ".log" : part_ % 2 ? "a.log" : "b.log"), written_ == 0);
    return file_ >= 0;
}

// ---- whoever says something

void LogFile::put_in(const char* text, size_t size) {
    const size_t at = new_head_ % limits_.memory, n = std::min(size, limits_.memory - at);
    std::memcpy(memory_.get() + at, text, n);
    std::memcpy(memory_.get(), text + n, size - n);
    new_head_ += size;
}

void LogFile::write(log::Level level, std::string_view line) {
    if (!is_open()) return;
    const Hold hold(*this);
    constexpr char letters[] = {'D', 'I', 'W', 'E'};
    char head[32];
    const int n = std::snprintf(head, sizeof head, "%9.3f %c ", seconds() - started_, letters[int(level)]);
    const size_t size = size_t(n) + line.size() + 1;
    if (hold && COOP_MUT("the_game_waits_for_the_disk"))
        while (head_ - tail_ + size > limits_.memory) ring(), a_moment();
    if (!hold || head_ - tail_ + size > limits_.memory) {
        dropped_++;
        if (hold && failures_ == 0) ring();  // else tick() asks it again
        return;
    }
    put_in(head, size_t(n));
    put_in(line.data(), line.size());
    put_in("\n", 1);
    head_.store(new_head_, std::memory_order_release);  // a whole line, or nothing of it
    lines_++;
    bytes_ += size;
    if (failures_ == 0 && ((level == log::Level::Error && !COOP_MUT("errors_wait_too")) || head_ - tail_ > limits_.memory / 2)) ring();
}

void LogFile::ring() {
    last_ring_ = seconds();
    if (!rung_.exchange(true)) bell_->ring();
}

void LogFile::tick() {
    if (!is_open()) return;
    if (const u64 dropped = dropped_; dropped != dropped_told_ && head_ - tail_ < limits_.memory / 2) {
        char text[80];
        std::snprintf(text, sizeof text, "log: %llu lines are missing here, the disk was too slow or full", static_cast<unsigned long long>(dropped - dropped_told_));
        dropped_told_ = dropped;
        write(log::Level::Warn, text);
    }
    if (head_ != tail_ && seconds() - last_ring_ >= kFlushEvery) ring();
}

void LogFile::flush() {
    if (!is_open()) return;
    const u32 refused = refused_;
    ring();
    for (int i = 0; i < kLongestWait && head_ != tail_ && refused == refused_; i++) a_moment();
}

void LogFile::close() {
    if (!is_open()) return;
    flush();
    ends_ = true;
    bell_->ring();
    thread_.join();
    if (file_ >= 0) shut(file_.exchange(-1));
}

LogFile::Numbers LogFile::numbers() {
    const Numbers all{lines_, bytes_, dropped_, int(writes_), int(refused_), double(slowest_us_.exchange(0)) / 1e6};
    Numbers since = all;
    since.lines -= before_.lines, since.bytes -= before_.bytes, since.dropped -= before_.dropped, since.writes -= before_.writes, since.refused -= before_.refused;
    before_ = all;
    return since;
}

// ---- the thread of the log

void LogFile::live() {
    stay_behind_the_game();
    while (!ends_) {
        bell_->wait();
        rung_ = false;
        write_out();
    }
}

size_t LogFile::put(const char* data, size_t size) {
    const bool takes = !limits_.disk || limits_.disk();
    // The disk can be there again and the file not: after a while it is opened once more, behind what is in it.
    if ((file_ < 0 || failures_ >= kMostFailures) && !open_part()) return 0;
    return takes ? put_all(file_, data, size) : 0;
}

void LogFile::write_out() {
    while (at_the_disk_.test_and_set(std::memory_order_acquire)) a_moment();
    const size_t to = head_.load(std::memory_order_acquire);
    for (size_t from = tail_; from != to;) {
        const size_t at = from % limits_.memory, n = std::min(to - from, limits_.memory - at);
        const size_t limit = part_ == 0 ? limits_.beginning : limits_.later;
        const double begin_at = real_seconds();
        const bool is_full = written_ + n > limit && written_ > 0 && !COOP_MUT("log_without_limit");
        const size_t done = is_full && !begin(part_ + 1) ? 0 : put(memory_.get() + at, n);
        slowest_us_ = std::max(u32(slowest_us_), u32((real_seconds() - begin_at) * 1e6));
        writes_++;
        written_ += done;
        from += COOP_MUT("what_the_disk_refuses_is_gone") ? n : done;
        tail_.store(from, std::memory_order_release);
        if (done == n) {
            failures_ = 0;
            continue;
        }
        failures_++, refused_++;
        break;  // tick() asks for it again
    }
    at_the_disk_.clear(std::memory_order_release);
}

void LogFile::flush_in_a_crash() noexcept {
    // The thread of the log can be in the middle of it. If it does not come back soon, twice is better than not at all.
    bool mine = false;
    for (int i = 0; i < 50 && !mine; i++) {
        mine = !at_the_disk_.test_and_set();
        if (!mine) a_moment();
    }
    const size_t to = head_;
    for (size_t from = tail_; file_ >= 0 && to - from <= limits_.memory && from != to;) {
        const size_t at = from % limits_.memory, n = std::min(to - from, limits_.memory - at);
        if (put_all(file_, memory_.get() + at, n) != n) break;
        from += n;
    }
    tail_ = to;
    if (mine) at_the_disk_.clear();
}

// ---- LogFilter

namespace {

/// The same for lines that differ only in their numbers.
u64 shape_of(std::string_view line) {
    Digest digest;
    bool in_number = false;
    for (const char c : line.substr(0, 120)) {
        const bool digit = (c >= '0' && c <= '9') || (in_number && (c == '.' || c == ','));
        if (!digit) digest.add(u8(c));
        else if (!in_number) digest.add('0');
        in_number = digit;
    }
    return digest.value();
}

}  // namespace

std::string LogFilter::finish(Message& m) {
    const int more = m.count - most_;
    m.count = 0;
    m.since = seconds();
    return more > 0 ? "… " + std::to_string(more) + " more like this: " + m.example : "";
}

bool LogFilter::pass(std::string_view line) {
    const u64 shape = shape_of(line);
    Message& m = messages_[shape % kMessages];
    if (m.shape != shape || seconds() - m.since >= kSeconds) {
        if (std::string note = finish(m); !note.empty()) unsaid_ += (unsaid_.empty() ? "" : "\n") + note;
        m.shape = shape;
    }
    if (++m.count <= most_ || COOP_MUT("every_line_passes")) return true;
    if (m.count == most_ + 1) m.example = line.substr(0, 80);
    return false;
}

std::string LogFilter::left_out() {
    std::string out = std::move(unsaid_);
    unsaid_.clear();
    for (Message& m : messages_) {
        if (m.count <= most_ || seconds() - m.since < kSeconds) continue;
        const std::string note = finish(m);
        out += (out.empty() ? "" : "\n") + note;
    }
    return out;
}

}  // namespace coop::mod
