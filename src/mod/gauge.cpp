#include "mod/gauge.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <initializer_list>

namespace coop::mod {

namespace {

/// From here on it is none of these numbers, whatever it is.
constexpr float kNonsense = 100'000;
bool is_number(float value) { return (std::isfinite(value) && value >= 0 && value < kNonsense) || COOP_MUT("nonsense_is_a_number"); }

constexpr u64 bit(Headset::Asked what) { return u64(1) << int(what); }

constexpr const char* kNoNumber = "it has said something that is no number, and is not asked again";

}  // namespace

void Gauge::begin() {
    forget();
    seen_ = 0;
    count_.reset();
}

void Gauge::forget() {
    for (Said& s : said_) s.count = 0;
    dropped_.reset();
    frames_ = late_ = 0;
    seconds_ = longest_ = 0;
}

void Gauge::frame(double took, bool dark) {
    if ((dark && !COOP_MUT("a_load_is_a_late_frame")) || (took >= kNobody && !COOP_MUT("a_headset_on_the_table_is_a_late_frame"))) {
        seen_ = 0;
        if (!COOP_MUT("what_a_load_drops_is_told")) count_.reset();
        return;
    }
    seen_ += took;
    frames_++;
    late_ += took > kLate;
    seconds_ += took;
    longest_ = std::max(longest_, took);
}

void Gauge::note(Row row, float value) {
    Said& s = said_[row];
    if (s.count < s.of.size()) s.of[s.count++] = value;
}

const char* Gauge::ask(double now) {
    next_ = now + kEvery;
    ask_the_system();
    return ask_the_library();
}

void Gauge::ask_the_system() {
    for (const auto& [clock, row] : {std::pair{&headset_.cpu_clock, CpuClock}, std::pair{&headset_.gpu_clock, GpuClock}}) {
        if (!*clock) continue;
        auto ask = std::exchange(*clock, nullptr);
        const std::optional<float> mhz = ask();
        if ((!mhz || !is_number(*mhz)) && !COOP_MUT("asks_for_a_file_that_is_not_there")) continue;
        if (mhz && *mhz > 0) note(row, *mhz);
        *clock = std::move(ask);
    }
}

const char* Gauge::ask_the_library() {
    using Asked = Headset::Asked;
    const Library before = std::exchange(library_, COOP_MUT("asks_again_what_has_thrown") ? library_ : Library::Silent);  // until all have answered
    if (before == Library::Silent) return nullptr;
    if (rest_ > 0) {
        rest_--;
        library_ = before;
        return nullptr;
    }
    if (before == Library::Unasked) {
        if (headset_.knows && headset_.number && headset_.count)
            for (const Asked what : {Asked::AppCpu, Asked::AppGpu, Asked::Dropped, Asked::Gpu, Asked::Cpu, Asked::BusiestCore})
                if (headset_.knows(what)) knows_ |= bit(what);
        if (knows_ == 0) return "it does not say how busy it is, and is not asked again";
    }

    struct Number {
        Asked what;
        Row row;
        float times;  // to have it of a hundred, or in milliseconds
    };
    bool speaks = false;
    for (const Number& n : {Number{Asked::Cpu, Cpu, 100}, {Asked::BusiestCore, Core, 100}, {Asked::Gpu, Gpu, 100}, {Asked::AppCpu, AppCpu, 1000}, {Asked::AppGpu, AppGpu, 1000}}) {
        if (!(knows_ & bit(n.what))) continue;
        const float value = headset_.number(n.what).value_or(0);
        if (value == 0 && !COOP_MUT("silence_is_zero")) continue;  // not at this moment: nobody plays at 0 %
        if (!is_number(value)) return kNoNumber;
        note(n.row, value * n.times);
        speaks = true;
    }
    if (knows_ & bit(Asked::Dropped))
        if (const std::optional<i32> count = headset_.count(Asked::Dropped)) {
            if (*count < 0) return kNoNumber;
            // Here a 0 can be a number: when it has said others too, and has not been further already.
            const bool none = (!speaks && knows_ != bit(Asked::Dropped)) || count_.value_or(0) > 0;
            if (*count > 0 || !none || COOP_MUT("a_count_that_fails_begins_anew")) {
                // Less than before: it counts from the beginning again.
                dropped_ = dropped_.value_or(0) + (!count_ ? 0 : *count >= *count_ ? *count - *count_ : *count);
                count_ = count;
                speaks = true;
            }
        }
    library_ = Library::Speaks;
    silent_ = speaks ? 0 : silent_ + 1;
    if (silent_ < kPatience || COOP_MUT("asks_on_in_vain")) return nullptr;
    rest_ = kPatience - 1;
    return silent_ == kPatience ? "it knows how busy it is, and has said nothing in ten questions. From now on it is asked every ten seconds" : nullptr;
}

/// "45 % (most 52)"
std::string Gauge::said(Row row, int decimals, const char* unit) {
    Said& s = said_[row];
    if (s.count == 0) return {};
    std::sort(s.of.begin(), s.of.begin() + s.count);
    char text[80];
    std::snprintf(text, sizeof text, "%.*f %s (most %.*f)", decimals, double(s.of[s.count / 2]), unit, decimals, double(s.of[COOP_MUT("the_lowest_is_the_highest") ? 0 : s.count - 1]));
    return text;
}

std::string Gauge::line() {
    if (seconds_ < (COOP_MUT("a_moment_is_a_line") ? 1e-9 : kShortest)) return {};
    std::string all;
    const auto add = [&](const char* what, std::initializer_list<std::string> parts) {
        const char* before = what;
        for (const std::string& part : parts) {
            if (part.empty()) continue;
            all += before + part;
            before = ", ";
        }
        if (before != what) all += "; ";
    };
    const std::string core = said(Core, 0, "%");
    add("CPU ", {said(CpuClock, 0, "MHz"), said(Cpu, 0, "%"), core.empty() ? core : "busiest core " + core});
    add("GPU ", {said(GpuClock, 0, "MHz"), said(Gpu, 0, "%")});
    add("app ", {said(AppCpu, 1, "ms CPU"), said(AppGpu, 1, "ms GPU")});
    char text[120];
    std::snprintf(text, sizeof text, "frames %d in %.1f s, late %d, longest %.0f ms", frames_, seconds_, late_, longest_ * 1e3);
    all += text;
    if (dropped_) all += "; dropped " + std::to_string(*dropped_);
    if (dropped_ && count_) all += ", its count " + std::to_string(*count_);
    forget();
    return all;
}

}  // namespace coop::mod
