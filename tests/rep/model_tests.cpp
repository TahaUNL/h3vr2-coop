// Thousands of random games. "--seeds N" how many, "--seed S" one of them with its trace, "--first S" where
// to begin, "--threads N", "--small 1" with "--seed": made as small as possible first.
#include <atomic>
#include <chrono>
#include <cstdio>
#include <mutex>
#include <thread>

#include "game.hpp"
#include "testing.hpp"

using namespace coop;
using namespace coop::rep;

namespace {

u64 number(const char* option, u64 fallback) {
    const char* text = testing::option(option);
    return text ? std::strtoull(text, nullptr, 10) : fallback;
}

void show(const Setup& s, MakeWires wires) {
    const Verdict v = play(s, wires, true);
    std::printf("%s%s", describe(s).c_str(), v.trace.c_str());
}

void run_games(const char* what, MakeWires wires, u64 count) {
    if (testing::option("seed")) {
        Setup s = make_setup(number("seed", 0));
        if (testing::option("small")) s = shrink(s, wires);
        show(s, wires);
        CHECK_MSG(play(s, wires).problem.empty(), "seed %llu", static_cast<unsigned long long>(s.seed));
        return;
    }
    const u64 first = number("first", 1);
    count = number("seeds", count);
    std::atomic<u64> next = first;
    std::atomic<bool> stop = false;
    std::mutex mutex;
    std::vector<std::pair<u64, std::string>> failed;
    Verdict sum;
    const auto work = [&] {
        while (!stop) {
            const u64 seed = next++;
            if (seed >= first + count) return;
            const Verdict v = play(make_setup(seed), wires);
            const std::lock_guard lock(mutex);
            sum.operations += v.operations, sum.refused += v.refused, sum.events += v.events, sum.frames += v.frames;
            if (v.problem.empty()) continue;
            failed.push_back({seed, v.problem});
            if (failed.size() >= 10) stop = true;
        }
    };
    const auto start = std::chrono::steady_clock::now();
    std::vector<std::thread> threads;
    for (u64 i = number("threads", 3); i > 0; i--) threads.emplace_back(work);
    for (std::thread& t : threads) t.join();
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    std::printf("    %s: seeds %llu to %llu, %.0f per second; %llu operations applied, %llu requests refused, %llu events, %llu frames\n", what,
                static_cast<unsigned long long>(first), static_cast<unsigned long long>(std::min(next.load(), first + count) - 1), double(next - first) / seconds,
                static_cast<unsigned long long>(sum.operations), static_cast<unsigned long long>(sum.refused), static_cast<unsigned long long>(sum.events),
                static_cast<unsigned long long>(sum.frames));
    if (failed.empty()) return;
    std::ranges::sort(failed);
    for (const auto& [seed, problem] : failed) CHECK_MSG(false, "seed %llu: %s", static_cast<unsigned long long>(seed), problem.c_str());
    if (testing::option("fast")) return;
    std::printf("the first of them, made as small as possible:\n");
    show(shrink(make_setup(failed[0].first), wires), wires);
}

}  // namespace

TEST(Model_InMemory) { run_games("in memory", memory_wires, 5000); }
TEST(Model_OverTheNetwork) { run_games("over the network", session_wires, 1000); }
