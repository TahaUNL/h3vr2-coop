// Android; also runs on any Linux.
#if !defined(_WIN32)

#include <elf.h>
#include <link.h>
#include <signal.h>
#include <sys/syscall.h>
#include <sys/uio.h>
#include <time.h>
#include <ucontext.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <cstring>

#include "il2/guard.hpp"
#include "mod/crash.hpp"

namespace coop::mod {

namespace {

constexpr int kSignals[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT, SIGTRAP, SIGSYS};
constexpr int kCount = int(sizeof kSignals / sizeof *kSignals);

CrashRecord* g_record = nullptr;
void (*g_then)() = nullptr;
struct sigaction g_before[kCount];
pid_t g_thread = 0;
enum : int { kNobody, kWriting, kDone };
std::atomic<int> g_state = kNobody;

// ---- everything below may run in a signal handler: system calls and plain memory only

/// Memory that may not be there: false instead of a second crash.
bool peek(u64 address, void* into, size_t size) {
    iovec local{into, size}, remote{reinterpret_cast<void*>(address), size};
    return syscall(__NR_process_vm_readv, getpid(), &local, 1, &remote, 1, 0) == ssize_t(size);
}

/// Appends a text to what is in `to`. Returns the new length.
size_t add_text(char* to, size_t room, size_t length, const char* from) {
    u64 at = u64(from);
    while (at != 0 && length + 1 < room) {
        char c;
        if (!peek(at++, &c, 1) || c == '\0') break;
        to[length++] = c;
    }
    to[length] = '\0';
    return length;
}

struct Place {
    u64 pc = 0, sp = 0, lr = 0;
};
Place place_of(const void* context) {
    const mcontext_t& m = static_cast<const ucontext_t*>(context)->uc_mcontext;
#if defined(__aarch64__)
    return {m.pc, m.sp, m.regs[30]};
#elif defined(__x86_64__)
    return {u64(m.gregs[REG_RIP]), u64(m.gregs[REG_RSP]), 0};
#else
    return {};
#endif
}

bool in_code(const CrashRecord& r, u64 address) {
    for (const CrashRecord::Module& m : r.modules)
        if (address >= m.code_begin && address < m.code_end) return true;
    return false;
}

/// Is there a call in front of this address?
bool returns_to(u64 address) {
#if defined(__aarch64__)
    u32 instruction = 0;
    if ((address & 3) != 0 || !peek(address - 4, &instruction, 4)) return false;
    return (instruction & 0xFC000000) == 0x94000000 || (instruction & 0xFFFFFC1F) == 0xD63F0000;  // bl, blr
#elif defined(__x86_64__)
    u8 before[7];
    if (!peek(address - 7, before, sizeof before)) return false;
    return before[2] == 0xE8 || before[5] == 0xFF || before[4] == 0xFF || before[1] == 0xFF;
#else
    return false;
#endif
}

void find_frames(CrashRecord& r, const Place& place) {
    auto add = [&](u64 address) {
        if (r.frames < CrashRecord::kMostFrames) r.stack[r.frames++] = address;
    };
    if (in_code(r, place.lr)) add(place.lr);
    constexpr size_t kWords = 128;
    constexpr u64 kFar = 128 << 10;  // bytes of the stack to look at
    u64 words[kWords];
    const u64 begin = place.sp & ~u64(7);
    for (u64 at = begin; at < begin + kFar && r.frames < CrashRecord::kMostFrames; at += sizeof words) {
        if (!peek(at, words, sizeof words)) {  // the end of the stack is near: the last words one by one
            u64 word;
            for (u64 last = at; last < at + sizeof words && peek(last, &word, sizeof word); last += sizeof word)
                if (in_code(r, word) && returns_to(word)) add(word);
            break;
        }
        for (const u64 word : words)
            if (in_code(r, word) && returns_to(word)) add(word);
    }
}

void write_down(int signal, const siginfo_t* info, const void* context) {
    CrashRecord& r = *g_record;
    r.signal = signal;
    r.code = info->si_code;
    r.address = u64(info->si_addr);
    r.our_thread = syscall(__NR_gettid) == g_thread;
    r.feature[0] = r.what[0] = r.around[0] = '\0';
    r.frames = 0;
    if (r.our_thread) {
        if (g_running.feature) add_text(r.feature, sizeof r.feature, 0, g_running.feature);
        if (g_running.what) add_text(r.what, sizeof r.what, 0, g_running.what);
        Running outer;
        if (g_running.outer && peek(u64(g_running.outer), &outer, sizeof outer) && outer.feature) {
            size_t n = add_text(r.around, sizeof r.around, 0, outer.feature);
            n = add_text(r.around, sizeof r.around, n, ": ");
            add_text(r.around, sizeof r.around, n, outer.what);
        }
    }
    const Place place = place_of(context);
    r.pc = place.pc;
    std::atomic_signal_fence(std::memory_order_seq_cst);
    r.happened = CrashRecord::kHappened;  // what follows helps, but is not needed
    find_frames(r, place);
}

/// Puts the handler that was there before back in its place and lets it have the crash.
void hand_on(int signal, siginfo_t* info) {
    for (int i = 0; i < kCount; i++)
        if (kSignals[i] == signal) sigaction(signal, &g_before[i], nullptr);
    // A fault happens again as soon as the instruction is repeated. What was sent (abort) does not.
    if (info->si_code > 0 && signal != SIGABRT && signal != SIGSYS) return;
    const pid_t process = getpid(), thread = pid_t(syscall(__NR_gettid));
    if (syscall(__NR_rt_tgsigqueueinfo, process, thread, signal, info) != 0) syscall(__NR_tgkill, process, thread, signal);
}

void on_signal(int signal, siginfo_t* info, void* context) {
    const int error = errno;
    int nobody = kNobody;
    if (g_state.compare_exchange_strong(nobody, kWriting)) {
        write_down(signal, info, context);
        if (g_then) g_then();
        g_state = kDone;
    } else {
        // Another thread has crashed first and is still writing: give it a moment before the process ends.
        const timespec moment{0, 10'000'000};
        for (int i = 0; i < 50 && g_state == kWriting; i++) nanosleep(&moment, nullptr);
    }
    hand_on(signal, info);
    errno = error;
}

// ---- until here

/// Libraries whose addresses mean something to us. The program itself has no name.
int find_modules(dl_phdr_info* info, size_t, void* into) {
    CrashRecord& r = *static_cast<CrashRecord*>(into);
    const char* path = info->dlpi_name ? info->dlpi_name : "";
    const char* slash = std::strrchr(path, '/');
    const char* name = slash ? slash + 1 : path;
    const u64 own = u64(reinterpret_cast<uintptr_t>(&find_modules));
    u64 begin = 0, end = 0;
    for (int i = 0; i < info->dlpi_phnum; i++) {
        const auto& p = info->dlpi_phdr[i];
        if (p.p_type != PT_LOAD || !(p.p_flags & PF_X)) continue;
        const u64 from = u64(info->dlpi_addr) + p.p_vaddr, to = from + p.p_memsz;
        begin = begin == 0 ? from : begin < from ? begin : from;
        end = end > to ? end : to;
    }
    const bool ours = own >= begin && own < end;
    bool wanted = ours;
    for (const char* known : {"libil2cpp.so", "libunity.so", "lib_burst_generated.so", "libc.so", "libsl2.so"}) wanted |= std::strcmp(name, known) == 0;
    if (!wanted || end == 0) return 0;
    for (CrashRecord::Module& m : r.modules) {
        if (m.code_end != 0) continue;
        std::strncpy(m.name, *name ? name : "the program", sizeof m.name - 1);
        m.base = u64(info->dlpi_addr);
        m.code_begin = begin;
        m.code_end = end;
        break;
    }
    return 0;
}

}  // namespace

void catch_crashes(CrashRecord* record, void (*then)()) {
    std::memset(record, 0, sizeof *record);
    dl_iterate_phdr(find_modules, record);
    g_record = record;
    g_then = then;
    g_thread = pid_t(syscall(__NR_gettid));
    g_state = kNobody;
    struct sigaction action {};
    action.sa_sigaction = on_signal;
    action.sa_flags = SA_SIGINFO | SA_ONSTACK;  // a stack that is full has no room for a handler
    sigemptyset(&action.sa_mask);
    for (int i = 0; i < kCount; i++) {
        struct sigaction before {};
        sigaction(kSignals[i], &action, &before);
        if (before.sa_sigaction != on_signal) g_before[i] = before;  // else it was still ours
    }
}

void ignore_crashes() { g_state = kDone; }

}  // namespace coop::mod

#endif
