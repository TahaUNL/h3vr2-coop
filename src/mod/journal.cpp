#include "mod/journal.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "base/hash.hpp"
#include "base/mutation.hpp"
#include "mod/clock.hpp"
#include "mod/crash.hpp"

#if defined(_WIN32)
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>
#endif

namespace coop::mod {

struct Journal::Record {
    char name[32];
    u8 strikes;  // crashes in a row among the runs in which it was on
    u8 on;       // in this run
    u8 verdict;
    u8 reserved[5];
};

namespace {
constexpr u32 kMagic = 0x4A434833;  // "3HCJ"
constexpr u32 kFormat = 1;
constexpr int kMostRecords = 32;
constexpr int kStrikesToStayOff = 2;
constexpr float kAllWasWell = 5 * 60, kLongAgo = 60 * 60;  // seconds of play before a crash
enum : u32 { kRunning = 1, kClosed = 2 };
}  // namespace

/// The file. Everything in it is read with suspicion: it can be cut, damaged or of another version.
struct JournalPage {
    struct Known {
        char name[32];
        u8 strikes, on, verdict;
        u8 reserved[5];
    };
    u32 magic, format;
    u64 identity;
    u64 check;        // over `known`
    u32 state;
    u32 is_proven;
    u32 working;      // 1 + index in `known`
    float played;     // seconds, since the last begins_anew()
    double seconds;   // since the start, of the last frame
    Known known[kMostRecords];
    CrashRecord crash;
};
static_assert(sizeof(JournalPage) <= 4096);

namespace {

constexpr size_t kFileSize = 4096;

JournalPage* map_file(const std::string& path, void*& handle) {
#if defined(_WIN32)
    const HANDLE file = CreateFileA(path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return nullptr;
    handle = CreateFileMappingA(file, nullptr, PAGE_READWRITE, 0, DWORD(kFileSize), nullptr);
    CloseHandle(file);
    return handle ? static_cast<JournalPage*>(MapViewOfFile(handle, FILE_MAP_ALL_ACCESS, 0, 0, kFileSize)) : nullptr;
#else
    (void)handle;
    const int file = ::open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (file < 0) return nullptr;
    void* page = MAP_FAILED;
    if (ftruncate(file, off_t(kFileSize)) == 0) page = mmap(nullptr, kFileSize, PROT_READ | PROT_WRITE, MAP_SHARED, file, 0);
    ::close(file);
    return page == MAP_FAILED ? nullptr : static_cast<JournalPage*>(page);
#endif
}

void unmap_file(JournalPage* page, void* handle) {
#if defined(_WIN32)
    UnmapViewOfFile(page);
    CloseHandle(handle);
#else
    (void)handle;
    munmap(page, kFileSize);
#endif
}

template <size_t N>
std::string text_of(const char (&chars)[N]) {
    return std::string(chars, size_t(std::find(chars, chars + N, '\0') - chars));
}

std::string place_of(const CrashRecord& r, u64 address) {
    char text[80];
    for (const CrashRecord::Module& m : r.modules) {
        if (address < m.code_begin || address >= m.code_end) continue;
        std::snprintf(text, sizeof text, "%s+0x%llx", text_of(m.name).c_str(), static_cast<unsigned long long>(address - m.base));
        return text;
    }
    std::snprintf(text, sizeof text, "0x%llx", static_cast<unsigned long long>(address));
    return text;
}

u64 check_of(const JournalPage& page) { return hash64({reinterpret_cast<const u8*>(page.known), sizeof page.known}, kFormat); }

}  // namespace

std::string Journal::Crash::text() const {
    char when[48];
    std::snprintf(when, sizeof when, "%.0f s after the start, ", after);
    std::string out = when + cause;
    if (!feature.empty()) out += "; at work: " + feature + ": " + what;
    if (!around.empty()) out += " (inside " + around + ")";
    return out;
}

Journal::~Journal() {
    if (page_ == nullptr) return;
    ignore_crashes();
    if (mapped_) unmap_file(page_, handle_);
    else delete page_;
}

bool Journal::open(const std::string& path, u64 identity) {
    page_ = map_file(path, handle_);
    mapped_ = page_ != nullptr;
    if (!mapped_) page_ = new JournalPage{};
    read_last(identity);
    started_ = seconds();
    return mapped_;
}

void Journal::read_last(u64 identity) {
    static_assert(sizeof(Record) == sizeof(JournalPage::Known));
    const JournalPage last = *page_;
    JournalPage now{};
    now.magic = kMagic;
    now.format = kFormat;
    now.identity = identity;

    const bool ours = last.magic == kMagic && last.format == kFormat;
    if (ours) {
        if (last.crash.happened == CrashRecord::kHappened) {
            const CrashRecord& r = last.crash;
            Crash crash;
            crash.after = last.seconds;
            crash.feature = text_of(r.feature);
            crash.what = text_of(r.what);
            crash.around = text_of(r.around);
            char cause[64];
            std::snprintf(cause, sizeof cause, r.signal < 0 || r.signal > 255 ? "exception %08x at 0x%llx in " : "signal %d at 0x%llx in ", unsigned(r.signal),
                          static_cast<unsigned long long>(r.address));
            crash.cause = cause + place_of(r, r.pc);
            for (u32 i = 0; i < std::min(r.frames, u32(CrashRecord::kMostFrames)); i++) crash.stack.push_back(place_of(r, r.stack[i]));
            crash_ = std::move(crash);
        } else if (last.state == kRunning && last.working > 0 && last.working <= kMostRecords) {
            hung_ = text_of(last.known[last.working - 1].name);
        }
    }

    if (ours && last.identity == identity && last.check == check_of(last)) {
        std::memcpy(now.known, last.known, sizeof now.known);
        const std::string guilty = crash_ ? crash_->feature : COOP_MUT("killed_is_a_crash") ? hung_ : std::string();
        for (JournalPage::Known& k : now.known) {
            if (k.name[0] == '\0') continue;
            const bool was_it = guilty == k.name;
            const bool all_was_well = last.played >= kAllWasWell && !COOP_MUT("one_crash_spoils_the_next_evening");
            if (was_it && last.played >= kLongAgo) k.strikes = 0;  // the one before
            if (was_it) k.strikes = u8(std::min(k.strikes + 1, kStrikesToStayOff));
            else if (k.on && last.is_proven && !COOP_MUT("journal_never_forgets")) k.strikes = 0;
            const Verdict verdict = k.strikes >= kStrikesToStayOff && !COOP_MUT("journal_always_forgives") ? Verdict::Off
                                    : was_it && all_was_well                                            ? Verdict::GoesOn
                                    : was_it                                                            ? Verdict::OffOnce
                                                                                                        : Verdict::Run;
            k.verdict = u8(verdict);
            k.on = 0;
        }
    }
    now.state = kRunning;
    now.check = check_of(now);
    // In one piece, so that a process that ends right here leaves the old run or the new one.
    std::memcpy(page_, &now, sizeof now);
}

Journal::Record* Journal::find(std::string_view feature, bool add) {
    if (page_ == nullptr || feature.empty()) return nullptr;
    const std::string name(feature.substr(0, sizeof(Record::name) - 1));
    for (JournalPage::Known& k : page_->known) {
        if (k.name[0] == '\0' && add) std::memcpy(k.name, name.c_str(), name.size() + 1);
        if (name == k.name) return reinterpret_cast<Record*>(&k);
        if (k.name[0] == '\0') break;
    }
    return nullptr;
}

Journal::Verdict Journal::verdict(std::string_view feature) const {
    const Record* record = const_cast<Journal*>(this)->find(feature, false);
    return record ? Verdict(record->verdict) : Verdict::Run;
}

bool Journal::has_crashed(std::string_view feature) const {
    const Record* record = const_cast<Journal*>(this)->find(feature, false);
    return record && record->strikes > 0;
}

u32 Journal::runs(std::string_view feature) {
    Record* record = find(feature, true);
    if (record == nullptr) return 0;
    record->on = 1;
    record->verdict = u8(Verdict::Run);
    page_->check = check_of(*page_);
    return 1 + u32(reinterpret_cast<JournalPage::Known*>(record) - page_->known);
}

u32 Journal::forgive(std::string_view feature) {
    if (Record* record = find(feature, true); record && record->strikes >= kStrikesToStayOff) record->strikes = 0;
    return runs(feature);
}

void Journal::proven() {
    if (page_) page_->is_proven = 1;
}

void Journal::played(double seconds) {
    if (page_) page_->played += float(seconds);
}

void Journal::begins_anew() {
    if (page_ && !COOP_MUT("alone_is_as_good_as_together")) page_->played = 0;
}

void Journal::watch(void (*then)()) {
    if (page_ == nullptr) return;
    then_ = then;
    catch_crashes(&page_->crash, then);
}

volatile u32* Journal::at_work() {
    static u32 nowhere = 0;
    return page_ ? &page_->working : &nowhere;
}

bool Journal::alive() {
    if (page_ == nullptr) return false;
    page_->seconds = seconds() - started_;
    if (page_->crash.happened != CrashRecord::kHappened || page_->state == kClosed) return false;
    catch_crashes(&page_->crash, then_);
    return true;
}

void Journal::closed() {
    ignore_crashes();
    if (page_) page_->state = kClosed;
}

void Journal::goes_on() {
    if (page_ == nullptr) return;
    page_->state = kRunning;
    watch(then_);
}

}  // namespace coop::mod
