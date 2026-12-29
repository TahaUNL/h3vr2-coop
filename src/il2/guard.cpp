#include "il2/guard.hpp"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <exception>
#include <string>

#include "base/log.hpp"
#include "il2/error.hpp"

namespace il2 {

const char* to_string(Error::Kind kind) {
    switch (kind) {
        case Error::Kind::Managed: return "game exception";
        case Error::Kind::MissingSymbol: return "missing symbol";
        case Error::Kind::NullObject: return "null";
        case Error::Kind::DeadObject: return "destroyed object";
        case Error::Kind::BadCast: return "wrong type";
        case Error::Kind::Other: break;
    }
    return "error";
}

}  // namespace il2

namespace coop {

namespace {
double steady_seconds() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}
}  // namespace

Bolt g_bolt;
Running g_running;
GuardCallbacks g_guard_callbacks;
double (*g_guard_clock)() = steady_seconds;

void Feature::set_on(bool value) {
    state = value ? State::On : State::Off;
    if (!COOP_MUT("old_errors_count")) recent = 0;
}

namespace {
std::vector<const char*>& awake() {
    static std::vector<const char*> names;
    return names;
}
}  // namespace

Feature always_awake(const char* name, double trip_seconds) {
    std::vector<const char*>& names = awake();
    if (std::none_of(names.begin(), names.end(), [&](const char* one) { return std::strcmp(one, name) == 0; })) names.push_back(name);
    Feature feature{name};
    feature.awake_always = true;
    feature.trip_seconds = trip_seconds;
    return feature;
}
const std::vector<const char*>& names_of_the_awake() { return awake(); }

namespace detail {

RunningScope::RunningScope(const char* feature, const char* what) {
    before.feature = g_running.feature;
    before.what = g_running.what;
    before.outer = g_running.outer;
    g_running.outer = before.feature ? &before : nullptr;
    g_running.what = what;
    g_running.feature = feature;
}

RunningScope::~RunningScope() {
    if (COOP_MUT("running_not_restored")) return;
    g_running.feature = before.feature;
    g_running.what = before.what;
    g_running.outer = before.outer;
}

namespace {

void book(Feature& feature, const char* what, const char* kind, const char* text) {
    const std::string all = std::string(what) + ": " + kind + ": " + text;
    const size_t line = std::min(all.find('\n'), all.size());
    feature.last_error[all.copy(feature.last_error, std::min(line, sizeof feature.last_error - 1))] = 0;
    feature.errors++;
    const char* told = COOP_MUT("stack_not_told") ? feature.last_error : all.c_str();
    if (g_guard_callbacks.error) g_guard_callbacks.error(feature, what, told);
    else COOP_ERROR("%s: %s", feature.name, told);

    const u32 limit = std::clamp(feature.trip_errors, 1u, Feature::kMostErrors);
    const double now = g_guard_clock();
    feature.error_times[feature.recent++ % limit] = now;
    if (feature.state != Feature::State::On || feature.recent < limit) return;
    const double oldest = feature.error_times[feature.recent % limit];
    if (now - oldest > feature.trip_seconds && !COOP_MUT("breaker_ignores_time")) return;
    feature.state = Feature::State::Tripped;
    if (g_guard_callbacks.tripped) g_guard_callbacks.tripped(feature);
    else COOP_ERROR("%s: switched off after %u errors within %.0f s", feature.name, limit, feature.trip_seconds);
}

}  // namespace

void guard_failed(Feature& feature, const char* what) {
    try {
        throw;
    } catch (const il2::Error& e) {
        book(feature, what, il2::to_string(e.kind), e.what());
    } catch (const std::exception& e) {
        book(feature, what, "C++ exception", e.what());
    } catch (...) {
        book(feature, what, "foreign exception", "most likely a game exception that came through a direct call");
    }
}

}  // namespace detail
}  // namespace coop
