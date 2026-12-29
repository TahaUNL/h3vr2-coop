// The queue behind work.hpp.
#pragma once

#include <functional>
#include <vector>

#include "mod/work.hpp"

namespace coop::mod {

class WorkQueue {
public:
    JobId add(Feature& feature, const char* what, float urgency, std::function<bool()> step, work::Lives lives);
    void set_urgency(JobId id, float urgency);
    void cancel(JobId id);
    bool pending(JobId id) const;
    size_t waiting() const { return jobs_.size(); }

    /// Works for about `budget` seconds, but does one step at least.
    void run(double budget);

    /// The world (or the session, or the game) is over: forgets the jobs that live no longer than it.
    void end(work::Lives lives);
    /// The feature was switched off.
    void forget(const Feature& feature);
    /// Everybody goes to sleep who is not awake always.
    void forget_sleepers();

private:
    struct Job {
        JobId id = 0;
        Feature* feature = nullptr;
        const char* what = "";
        double since = 0;       // when it was added, minus the head start: the smallest is next
        double added = 0;
        work::Lives lives = work::Lives::World;
        u32 asleep_in = 0;      // had nothing to do in this run
        std::function<bool()> step;
    };
    Job* find(JobId id);
    Job* next();
    bool step(Job& job);

    std::vector<Job> jobs_;
    JobId last_id_ = 0;
    u32 run_ = 0;
    double next_report_ = 0;
};

/// The queue of this process, which the functions of work.hpp use.
WorkQueue& work_queue();

}  // namespace coop::mod
