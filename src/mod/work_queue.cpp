#include "mod/work_queue.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include "base/log.hpp"
#include "base/mutation.hpp"
#include "mod/clock.hpp"

namespace coop::mod {

namespace {
constexpr double kNothingDone = 50e-6;  // a step that returns false faster than this is still waiting for something
constexpr double kSlow = 0.008;         // one step this long is a visible hitch
constexpr double kReportEvery = 10;

double usable(float urgency) { return std::isfinite(urgency) ? double(urgency) : 0; }
}  // namespace

JobId WorkQueue::add(Feature& feature, const char* what, float urgency, std::function<bool()> step, work::Lives lives) {
    if (!step) return 0;
    if (++last_id_ == 0) ++last_id_;
    Job job;
    job.id = last_id_;
    job.feature = &feature;
    job.what = what;
    job.added = seconds();
    job.since = job.added - usable(urgency);
    job.lives = lives;
    job.step = std::move(step);
    jobs_.push_back(std::move(job));
    return last_id_;
}

WorkQueue::Job* WorkQueue::find(JobId id) {
    const auto at = std::find_if(jobs_.begin(), jobs_.end(), [id](const Job& j) { return j.id == id; });
    return at == jobs_.end() ? nullptr : &*at;
}

void WorkQueue::set_urgency(JobId id, float urgency) {
    if (Job* job = find(id)) job->since = job->added - usable(urgency);
}

void WorkQueue::cancel(JobId id) {
    std::erase_if(jobs_, [id](const Job& j) { return j.id == id; });
}

bool WorkQueue::pending(JobId id) const {
    return id != 0 && std::any_of(jobs_.begin(), jobs_.end(), [id](const Job& j) { return j.id == id; });
}

WorkQueue::Job* WorkQueue::next() {
    Job* best = nullptr;
    for (Job& job : jobs_) {
        if (job.asleep_in == run_) continue;
        if (best == nullptr || job.since < best->since) best = &job;  // equal: the one that came first
    }
    return best;
}

/// False when the job has come to its end.
bool WorkQueue::step(Job& job) {
    const JobId id = job.id;
    Feature& feature = *job.feature;
    const char* what = job.what;
    // The step may add, cancel and forget jobs, itself included: it runs outside of the list.
    std::function<bool()> function = std::move(job.step);
    bool done = false;
    const double begin = seconds();
    const bool ran = guard(feature, what, [&] { done = function(); });
    const double took = seconds() - begin;

    if (took > kSlow && begin >= next_report_) {
        next_report_ = begin + kReportEvery;
        COOP_WARN("work: one step of %s: %s took %.1f ms", feature.name, what, took * 1e3);
    }
    Job* still = find(id);
    if (still == nullptr) return false;
    if (done || !ran) {
        cancel(id);
        return false;
    }
    still->step = std::move(function);
    if (took < kNothingDone) still->asleep_in = run_;
    return true;
}

void WorkQueue::run(double budget) {
    if (++run_ == 0) ++run_;
    const double end = seconds() + budget;
    while (Job* job = next()) {
        step(*job);
        if (seconds() >= end) break;
    }
}

void WorkQueue::end(work::Lives lives) {
    if (COOP_MUT("jobs_survive_their_world") && lives == work::Lives::World) return;
    std::erase_if(jobs_, [lives](const Job& j) { return j.lives <= lives; });
}

void WorkQueue::forget(const Feature& feature) {
    std::erase_if(jobs_, [&](const Job& j) { return j.feature == &feature; });
}

void WorkQueue::forget_sleepers() {
    std::erase_if(jobs_, [](const Job& j) { return !j.feature->awake_always; });
}

WorkQueue& work_queue() {
    static WorkQueue queue;
    return queue;
}

namespace work {

JobId add(Feature& feature, const char* what, float urgency, std::function<bool()> step, Lives lives) {
    return work_queue().add(feature, what, urgency, std::move(step), lives);
}
void set_urgency(JobId id, float urgency) { work_queue().set_urgency(id, urgency); }
void cancel(JobId& id) {
    work_queue().cancel(id);
    id = 0;
}
bool pending(JobId id) { return work_queue().pending(id); }

}  // namespace work
}  // namespace coop::mod
