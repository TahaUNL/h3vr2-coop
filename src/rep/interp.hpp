// Showing streamed values evenly although they arrive unevenly: a little in the past, blended between
// the samples. One clock per sender, so that everything of one player is shown for the same moment, and
// one track per streamed thing.
//
//   in streamed():  track.push(e.stream_time(kPose), decode(e.stream(kPose)));
//   every frame:    show(track.at(registry.playback(e.owner)));
//
// What a feature gets, also over a network that stops for a moment now and then, as every wireless one does:
//
//   - A thing goes the way that its owner has moved it, never backwards and without jumps, except where
//     `cut` says that it jumps.
//   - While nothing is heard of a sender all that is his stands still. Then all of it catches up, at most
//     2.3 times as fast as he was. So what he holds stays in his hand, and nothing has to be done for it.
//   - What lay still starts when it started, or a moment later when that is heard of too late.
//   - After a silence of more than a third of a second a thing goes straight to where it is now, within a third
//     of a second, however far that is. Who wants a jump for that looks at the distance.
#pragma once

#include <algorithm>
#include <array>
#include <utility>

#include "base/math.hpp"
#include "base/mutation.hpp"
#include "base/types.hpp"

namespace coop::rep {

/// Time between two samples of something that moves (Replicator::network_tick()).
inline constexpr double kNetworkTick = 1.0 / 36;

/// Which moment of a sender to show now, in his time: to be compared with stream_time() and with the
/// time of his events. It never goes back, unless his clock does or has stood still while nothing was heard of him.
struct Playback {
    double time = 0;
    /// The last moment of his of which everything that he said then has arrived: a thing without a sample was at rest.
    double newest = 0;
    /// The last such moments, the newest first: one for each of his network ticks, unless something of it is missing.
    /// After a pause also the one at which everything stood still. Empty: nothing was ever missing. For Track.
    std::array<double, 16> known{};
};

/// Time that goes on evenly, and a little faster or slower until it is right.
inline double caught_up(double time, double passed, double right) {
    time += passed;
    return time + (right - time) * std::min(passed / 0.25, 1.0);
}

/// The playback clock of one sender. It runs evenly, as little behind as the unevenness of the arrivals
/// allows: late enough that the next sample is there in time for 19 of 20. When nothing comes it goes on for
/// one tick and waits there, but not for ever: what he has said must happen. Then it is quicker until it is
/// right again. When he has stood still together with his clock it begins anew, where he is.
class PlaybackClock {
public:
    /// He was heard: what he has sent at `said`, a time of his. `now`: this machine's own clock. False when that was
    /// no news.
    bool heard(double said, double now);
    /// Nothing is missing of what he said at that moment.
    void complete(double said);
    void arrived(double said, double now) { heard(said, now), complete(said); }
    /// Once per frame.
    void advance(double now);
    Playback playback() const { return {time_, newest_, known_}; }
    /// The last moment of his that has been heard of.
    double said() const { return said_; }
    /// Between a sample's quickest possible arrival and its showing, in seconds.
    double delay() const { return delay_; }

private:
    void begin(double said, double transit);
    double lowest() const;
    bool heard_for_a_while() const;
    void know(double time);

    static constexpr int kBuckets = 8, kBins = 64;
    bool running_ = false;
    double time_ = 0, said_ = 0, newest_ = 0, now_ = 0;
    double delay_ = 0.05;
    // Quickest transit (his clock to ours) of the last two seconds, in buckets of a quarter second.
    std::array<double, kBuckets> quickest_{};
    double bucket_ = 0;
    // How long after the quickest possible arrival of one frame the next one was there: 5 ms per bin, the
    // last four seconds or so. Counted from the transit `base_`.
    std::array<float, kBins> waits_{};
    double base_ = 0;
    float weight_ = 1;
    std::array<double, 16> known_{};
};

/// A place between two samples `a` and `b`: at `a` for u = 0, at `b` for u = 1, and up to twice as far
/// when the next sample is overdue. `before` and `after` are the neighbours, for curves; one that does not
/// belong to the same movement has the distance 0.
template <class T>
struct Stretch {
    const T& before;
    const T& a;
    const T& b;
    const T& after;
    float to_a, length, from_b;  // seconds: before → a → b → after
    float u;

    /// The same place for one member: blend(s.of(&BodyPose::head)).
    template <class M, class C>
    Stretch<M> of(M C::*member) const {
        return {before.*member, a.*member, b.*member, after.*member, to_a, length, from_b, u};
    }
};

// What a Track shows between two samples. For a type of your own write `T blend(const Stretch<T>&)` next to
// it: blend its members, or take `s.u < 1 ? s.a : s.b` for what switches.
float blend(const Stretch<float>&);
/// A smooth curve through the samples. Where a movement keeps its direction or ends, it stays between them;
/// where it turns back it goes a little further, as the hand did.
Vec3 blend(const Stretch<Vec3>&);
Quat blend(const Stretch<Quat>&);
Pose blend(const Stretch<Pose>&);

/// The newest samples of one stream field, and the moment of it that is shown. That is the moment of the clock,
/// except for a thing whose samples come later than those of the others: it starts later and catches up.
/// `kRoom`: 8 are enough for the pauses that every network has, with fewer it jumps when much arrives at once.
template <class T, int kRoom = 16>
class Track {
public:
    bool empty() const { return count_ == 0; }
    void clear() { count_ = fresh_ = 0, ran_out_ = false, clock_ = kNever; }
    /// Not for an empty track.
    const T& newest() const { return sample(count_ - 1).value; }

    /// `cut`: a number that the owner raises when the thing jumps; samples with different numbers are never
    /// blended. `interval`: the time between two samples while it moves, when that is not every network
    /// tick; it is shown later by the difference and moves evenly all the same.
    void push(double time, const T& value, u32 cut = 0, double interval = kNetworkTick) {
        // What is pushed last is the truth, also when the sender's clock was set back.
        while (count_ > 0 && sample(count_ - 1).time >= time) {
            count_--;
            if (fresh_ > 0) fresh_--;
            else ran_out_ = false;
        }
        if (count_ == kRoom) {
            first_ = (first_ + 1) % kRoom;
            count_--;
        }
        // Nothing has to be waited for to show a jump.
        const bool jumps = count_ > 0 && sample(count_ - 1).cut != cut && !COOP_MUT("jumps_are_late");
        count_++;
        fresh_ = std::min(fresh_ + 1, count_);
        sample(count_ - 1) = {time, time, float(jumps ? kNetworkTick : interval), cut, value};
    }

    /// What to show; the first sample when it is too early for any. Once per frame, not for an empty track.
    T at(const Playback& now) {
        const double right = now.time - lag(sample(count_ - 1).interval), passed = now.time - clock_;
        clock_ = now.time;
        const bool starts = take_in(now, right);
        if (passed < 0) {
            moment_ = right;  // the first time, or his clock was set back
        } else if (!starts) {
            // Nobody sees how time passes while it lies still.
            const double until = lies_until(now);
            moment_ = std::max(moment_, moment_ < until ? std::min(right, until + passed) : caught_up(moment_, passed, right));
        }

        const int i = index();
        over_ = i == count_ - 1 ? further_by(now) : 0;
        ran_out_ = i == count_ - 1 && moment_ >= sample(i).time;
        if (over_ > 0) return further(i, over_);
        if (i == count_ - 1 || moment_ <= sample(i + 1).from) return sample(i).value;
        const Sample& to = sample(i + 1);
        return blend(stretch(i, to.from, (moment_ - to.from) / (to.time - to.from)));
    }

    /// The last at() is what every further one will give, until the next push().
    bool settled(const Playback& now) const {
        if (count_ == 0) return true;
        const double past = moment_ - sample(count_ - 1).time;
        return fresh_ == 0 && over_ == 0 && past >= 0 && (!goes_further(now) || past >= kNetworkTick + kReturn);
    }

private:
    struct Sample {
        double time;
        double from;  // when it leaves the sample before
        float interval;
        u32 cut;
        T value;
    };
    static constexpr double kReturn = 0.5, kNever = 1e300;

    Sample& sample(int i) { return samples_[size_t((first_ + i) % kRoom)]; }
    const Sample& sample(int i) const { return samples_[size_t((first_ + i) % kRoom)]; }
    static double lag(double interval) { return COOP_MUT("slow_ones_stutter") ? 0 : std::max(interval - kNetworkTick, 0.0); }
    /// The usual time between the samples i and i + 1, and the longest: without one for longer it lay still.
    double usual(int i) const { return std::max(sample(i).interval, sample(i + 1).interval); }
    double longest(int i) const { return std::max(3 * usual(i), 0.1); }
    /// Samples i and i + 1 belong to one movement.
    bool joined(int i) const { return sample(i).cut == sample(i + 1).cut && sample(i + 1).time - sample(i).time <= longest(i); }
    /// The sample at or before the moment that is shown.
    int index() const {
        int i = count_ - 1;
        while (i > 0 && sample(i).time > moment_) i--;
        return i;
    }

    /// When it leaves sample i for the next one. If that took long to come it lay still until shortly before, but when
    /// moments are missing there, it has moved since the last one that is known.
    double leaves(int i, const Playback& now) const {
        const Sample &a = sample(i), &b = sample(i + 1);
        if (a.cut != b.cut && !COOP_MUT("cut_is_blended")) return b.time;
        if (joined(i) || COOP_MUT("creeps_after_a_rest")) return a.time;
        const double latest = b.time - usual(i);
        for (double t : now.known)
            if ((t > 0 || COOP_MUT("no_list_is_a_pause")) && t < latest + kNetworkTick / 2 && !COOP_MUT("gaps_are_rests"))
                return std::max(a.time, std::min(t, latest));
        return std::max(a.time, latest);
    }

    /// The samples since the last at(). True when it starts to move now, because they have come too late.
    bool take_in(const Playback& now, double right) {
        const int first = count_ - std::exchange(fresh_, 0);
        const bool waited = first > 0 && first < count_ && ran_out_ && !COOP_MUT("snaps_back");
        if (waited && over_ > 0 && moment_ < sample(first).time - kNetworkTick / 2) {
            // It goes on from where it was seen when there was nothing newer.
            Sample& last = sample(first - 1);
            last.value = further(first - 1, over_);
            last.time = moment_;
        }
        for (int i = std::max(first, 1); i < count_; i++) sample(i).from = leaves(i - 1, now);
        if (!waited || over_ > 0 || right <= sample(first).from) return false;
        // A little late is made up at once, at most twice as fast. With what is left it is shown later.
        Sample& next = sample(first);
        moment_ = next.from = std::min({right, next.from + kNetworkTick, (next.from + next.time) / 2});
        return true;
    }

    /// It lies still from `moment_` until then.
    double lies_until(const Playback& now) const {
        const int i = index();
        if (i < count_ - 1) return sample(i + 1).from;
        return goes_further(now) && moment_ < sample(i).time + kNetworkTick + kReturn ? moment_ : kNever;
    }

    /// It was moving, and as far as is known the next sample can be on its way.
    bool goes_further(const Playback& now) const { return now.newest <= sample(count_ - 1).time && count_ > 1 && joined(count_ - 2); }
    /// How far beyond the newest sample: one tick, and slowly back when he stays away.
    double further_by(const Playback& now) const {
        const double past = moment_ - sample(count_ - 1).time;
        if (past <= 0 || !goes_further(now)) return 0;
        return std::min(past, kNetworkTick) * (COOP_MUT("overdue_stays_there") ? 1 : std::clamp(1 - (past - kNetworkTick) / kReturn, 0.0, 1.0));
    }
    T further(int i, double by) const {
        const double before = sample(i - 1).time;
        return blend(stretch(i - 1, before, 1 + std::min(by / (sample(i).time - before), 1.0)));
    }

    Stretch<T> stretch(int i, double from, double u) const {
        const Sample &a = sample(i), &b = sample(i + 1);
        const bool rested = from != a.time && !COOP_MUT("bends_while_it_is_seen");
        const bool left = !rested && i > 0 && joined(i - 1);
        // After a rest or a long time it ends straight. It can be faster then than what follows, and when that comes
        // while it is seen it must not change where it is.
        const bool right = !rested && i + 2 < count_ && joined(i + 1) && b.time - from <= 2 * usual(i);
        const Sample &before = left ? sample(i - 1) : a, &after = right ? sample(i + 2) : b;
        return {before.value, a.value, b.value, after.value, float(a.time - before.time), float(b.time - from),
                float(after.time - b.time), float(u)};
    }

    std::array<Sample, size_t(kRoom)> samples_{};
    int first_ = 0, count_ = 0, fresh_ = 0;  // the last `fresh_` have come since the last at()
    // The last at(): Playback::time, the moment of this thing, whether there was nothing newer, and how far beyond it.
    double clock_ = kNever, moment_ = 0;
    bool ran_out_ = false;
    double over_ = 0;
};

}  // namespace coop::rep
