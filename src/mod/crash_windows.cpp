// For the tests on the PC: the same promise as crash_posix.cpp, kept with what Windows has.
#if defined(_WIN32)

#include <windows.h>

#include <atomic>
#include <csignal>
#include <cstring>

#include "base/mutation.hpp"
#include "il2/guard.hpp"
#include "mod/crash.hpp"

namespace coop::mod {

namespace {

CrashRecord* g_record = nullptr;
void (*g_then)() = nullptr;
DWORD g_thread = 0;
LPTOP_LEVEL_EXCEPTION_FILTER g_before = nullptr;
void (*g_before_abort)(int) = SIG_DFL;
std::atomic<bool> g_done = false;

void add_text(char* to, size_t room, const char* from) {
    size_t length = std::strlen(to);
    while (from && *from && length + 1 < room) to[length++] = *from++;
    to[length] = '\0';
}

void write_down(int signal, u64 pc, u64 address) {
    if (g_record == nullptr || g_done.exchange(true)) return;
    CrashRecord& r = *g_record;
    r.signal = signal;
    r.code = 0;
    r.address = address;
    r.pc = pc;
    r.our_thread = GetCurrentThreadId() == g_thread;
    r.feature[0] = r.what[0] = r.around[0] = '\0';
    r.frames = 0;
    if (r.our_thread) {
        add_text(r.feature, sizeof r.feature, g_running.feature);
        add_text(r.what, sizeof r.what, g_running.what);
        if (const Running* outer = g_running.outer) {
            add_text(r.around, sizeof r.around, outer->feature);
            add_text(r.around, sizeof r.around, ": ");
            add_text(r.around, sizeof r.around, outer->what);
        }
    }
    r.happened = CrashRecord::kHappened;
    if (g_then) g_then();
}

LONG WINAPI on_exception(EXCEPTION_POINTERS* e) {
    const EXCEPTION_RECORD& what = *e->ExceptionRecord;
    write_down(int(what.ExceptionCode), u64(what.ExceptionAddress), what.NumberParameters > 1 ? u64(what.ExceptionInformation[1]) : 0);
    if (COOP_MUT("old_handler_is_forgotten")) return EXCEPTION_EXECUTE_HANDLER;
    return g_before ? g_before(e) : EXCEPTION_CONTINUE_SEARCH;
}

void on_abort(int signal) {
    write_down(signal, 0, 0);
    if (g_before_abort != SIG_DFL && g_before_abort != SIG_IGN) g_before_abort(signal);
}

}  // namespace

void catch_crashes(CrashRecord* record, void (*then)()) {
    std::memset(record, 0, sizeof *record);
    if (const auto program = reinterpret_cast<const u8*>(GetModuleHandleW(nullptr))) {
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(program);
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(program + dos->e_lfanew);
        CrashRecord::Module& m = record->modules[0];
        add_text(m.name, sizeof m.name, "the program");
        m.base = m.code_begin = u64(program);
        m.code_end = m.base + nt->OptionalHeader.SizeOfImage;
    }
    g_record = record;
    g_then = then;
    g_thread = GetCurrentThreadId();
    g_done = false;
    static bool installed = false;
    if (installed) return;
    installed = true;
    g_before = SetUnhandledExceptionFilter(on_exception);
    g_before_abort = std::signal(SIGABRT, on_abort);
}

void ignore_crashes() { g_done = true; }

}  // namespace coop::mod

#endif
