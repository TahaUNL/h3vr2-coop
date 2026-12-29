#include "child.hpp"

#include <chrono>
#include <cstdlib>
#include <thread>

#if defined(_WIN32)
#include <windows.h>
#else
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace coop::mod {

namespace {
constexpr int kPatience = 2000;  // times 5 ms
void moment() { std::this_thread::sleep_for(std::chrono::milliseconds(5)); }
}  // namespace

#if defined(_WIN32)

Ended run_child(const std::string& mode, const std::string& folder, const std::function<bool()>& meanwhile) {
    std::wstring program(1 << 15, L'\0');
    program.resize(GetModuleFileNameW(nullptr, program.data(), DWORD(program.size())));
    // The path can have any letters; what comes behind it is ours and has plain ones.
    const std::string rest = " --filter Child_ --child " + mode + " --folder \"" + folder + "\"";
    std::wstring line = L"\"" + program + L"\"" + std::wstring(rest.begin(), rest.end());
    // The address sanitizer would end the program before our handler sees the crash.
    _putenv_s("ASAN_OPTIONS", "handle_segv=0:handle_abort=0:handle_sigill=0:handle_sigfpe=0:handle_sigbus=0");
    STARTUPINFOW start{};
    start.cb = sizeof start;
    PROCESS_INFORMATION process{};
    Ended ended;
    const HANDLE nothing = CreateFileA("NUL", GENERIC_WRITE, FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    SetHandleInformation(nothing, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
    start.dwFlags = STARTF_USESTDHANDLES;
    start.hStdOutput = start.hStdError = nothing;
    ended.started = CreateProcessW(program.c_str(), line.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &start, &process) != 0;
    CloseHandle(nothing);
    _putenv_s("ASAN_OPTIONS", "");
    if (!ended.started) return ended;
    bool forced = false;
    for (int i = 0; WaitForSingleObject(process.hProcess, 0) == WAIT_TIMEOUT; i++) {
        if (i >= kPatience || (meanwhile && meanwhile())) {
            TerminateProcess(process.hProcess, 9);
            WaitForSingleObject(process.hProcess, INFINITE);
            forced = true;
            break;
        }
        moment();
    }
    DWORD code = 0;
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    ended.code = int(code);
    ended.badly = forced || code >= 0x80000000u || code == 3;  // 3: abort()
    return ended;
}

#else

Ended run_child(const std::string& mode, const std::string& folder, const std::function<bool()>& meanwhile) {
    Ended ended;
    const pid_t child = fork();
    if (child == 0) {
        if (!freopen("/dev/null", "w", stdout) || !freopen("/dev/null", "w", stderr)) _exit(98);
        execl("/proc/self/exe", "tests", "--filter", "Child_", "--child", mode.c_str(), "--folder", folder.c_str(), nullptr);
        _exit(99);
    }
    ended.started = child > 0;
    if (!ended.started) return ended;
    int status = 0;
    for (int i = 0; waitpid(child, &status, WNOHANG) == 0; i++) {
        if (i >= kPatience || (meanwhile && meanwhile())) {
            kill(child, SIGKILL);
            waitpid(child, &status, 0);
            break;
        }
        moment();
    }
    ended.badly = WIFSIGNALED(status);
    ended.code = ended.badly ? WTERMSIG(status) : WEXITSTATUS(status);
    return ended;
}

#endif

}  // namespace coop::mod
