// main() of every test executable, and the few functions behind testing.hpp.
#include "testing.hpp"

#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <exception>

namespace testing {

namespace {
int g_failures = 0;
int g_argc = 0;
char** g_argv = nullptr;
}  // namespace

std::vector<TestCase>& registry() {
    static std::vector<TestCase> r;
    return r;
}

int failures() { return g_failures; }

void report_failure(const char* file, int line, const char* expr, const std::string& message) {
    g_failures++;
    const char* base = file;
    for (const char* p = file; *p; p++)
        if (*p == '/' || *p == '\\') base = p + 1;
    std::printf("    FAILED %s:%d: %s%s%s\n", base, line, expr, message.empty() ? "" : " -- ", message.c_str());
    std::fflush(stdout);
}

std::string format(const char* fmt, ...) {
    char buffer[2048];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(buffer, sizeof buffer, fmt, args);
    va_end(args);
    return buffer;
}

const char* option(const char* name, const char* fallback) {
    for (int i = 1; i + 1 < g_argc; i++)
        if (std::strncmp(g_argv[i], "--", 2) == 0 && std::strcmp(g_argv[i] + 2, name) == 0) return g_argv[i + 1];
    return fallback;
}

namespace {

void run_guarded(const TestCase& t) {
    try {
        t.fn();
    } catch (const Stop&) {
    } catch (const std::exception& e) {
        report_failure(t.name, 0, "uncaught exception", e.what());
    } catch (...) {
        report_failure(t.name, 0, "uncaught exception", "of unknown type");
    }
}

bool flag(const char* name) {
    for (int i = 1; i < g_argc; i++)
        if (std::strcmp(g_argv[i], name) == 0) return true;
    return false;
}

int run_all() {
    const char* filter = option("filter");
    int run = 0, failed = 0;
    using Clock = std::chrono::steady_clock;
    auto start = Clock::now();
    for (const TestCase& t : registry()) {
        if (filter && !std::strstr(t.name, filter)) continue;
        if (flag("--list")) {
            std::printf("%s\n", t.name);
            continue;
        }
        run++;
        int before = g_failures;
        auto t0 = Clock::now();
        run_guarded(t);
        double ms = std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
        bool ok = g_failures == before;
        failed += !ok;
        std::printf("[ %s ] %s (%.0f ms)\n", ok ? "PASS" : "FAIL", t.name, ms);
        std::fflush(stdout);
    }
    if (flag("--list")) return 0;
    double secs = std::chrono::duration<double>(Clock::now() - start).count();
    bool ok = failed == 0 && run > 0;
    std::printf("%s: %d tests, %d failed, %.1f s\n", ok ? "PASSED" : "FAILED", run, failed, secs);
    return ok ? 0 : 1;
}

}  // namespace
}  // namespace testing

int main(int argc, char** argv) {
    testing::g_argc = argc;
    testing::g_argv = argv;
    return testing::run_all();
}
