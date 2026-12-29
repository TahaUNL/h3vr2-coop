// The streams of one player over a bad network, in miniature: what the registry promises about stream fields
// (docs/REP-LAYER.md) and nothing more. The newest value of a field wins, a lost one is sent again, order and
// arrival are anything.
#pragma once

#include <array>
#include <vector>

#include "game/bodies/fields.hpp"
#include "helpers.hpp"
#include "rep/interp.hpp"

namespace coop {

struct Path {
    double latency = 0.02, jitter = 0.005, loss = 0, twice = 0;
    double late = 0, late_by = 0.1;                // share of frames that come much later
    double outage_from = 1e9, outage_until = 1e9;  // nothing gets through
};

/// Fields are numbers below kFields. The receiver's callback gets (field, bytes, sample time).
class StreamPath {
public:
    static constexpr int kFields = 8;

    StreamPath(u64 seed, const Path& path) : path(path), random_(seed) {}
    Path path;
    rep::PlaybackClock clock;

    void set(int field, std::vector<u8> bytes, double time) {
        Field& f = fields_[size_t(field)];
        if (f.bytes == bytes) return;
        f = {std::move(bytes), time, true};
    }

    /// Once per network tick of the sender.
    void send(double now) {
        for (auto& [when, fields] : lost_)
            if (when <= now) {
                for (int i = 0; i < kFields; i++)
                    if (fields[size_t(i)] > 0 && fields[size_t(i)] == fields_[size_t(i)].sent_in) fields_[size_t(i)].dirty = true;
                when = 1e18;
            }
        std::erase_if(lost_, [](const auto& l) { return l.first > 1e17; });

        Frame frame;
        frame.number = ++frames_;
        std::array<u32, kFields> carried{};
        for (int i = 0; i < kFields; i++) {
            Field& f = fields_[size_t(i)];
            if (!f.dirty) continue;
            f.dirty = false;
            f.sent_in = frame.number;
            carried[size_t(i)] = frame.number;
            frame.fields.push_back({i, f.bytes, f.time});
        }
        if (frame.fields.empty()) return;
        const bool gone = random_.chance(path.loss) || (now >= path.outage_from && now < path.outage_until);
        if (gone) {
            lost_.push_back({now + 2 * path.latency + 0.03, carried});
            return;
        }
        const int copies = random_.chance(path.twice) ? 2 : 1;
        for (int i = 0; i < copies; i++) {
            frame.at = now + path.latency + random_.between(0, path.jitter) + (random_.chance(path.late) ? path.late_by : 0);
            under_way_.push_back(frame);
        }
    }

    /// Once per frame of the receiver, whose clock shows `now`.
    template <class F>
    void receive(double now, F&& got) {
        std::stable_sort(under_way_.begin(), under_way_.end(), [](const Frame& a, const Frame& b) { return a.at < b.at; });
        size_t done = 0;
        for (; done < under_way_.size() && under_way_[done].at <= now; done++) {
            double newest = 0;
            for (const Value& v : under_way_[done].fields) {
                newest = std::max(newest, v.time);
                if (under_way_[done].number <= seen_[size_t(v.field)]) continue;
                seen_[size_t(v.field)] = under_way_[done].number;
                got(v.field, Bytes{v.bytes}, v.time);
            }
            clock.arrived(newest, now);
        }
        under_way_.erase(under_way_.begin(), under_way_.begin() + std::ptrdiff_t(done));
        clock.advance(now);
    }

private:
    struct Field {
        std::vector<u8> bytes;
        double time = 0;
        bool dirty = false;
        u32 sent_in = 0;
    };
    struct Value {
        int field;
        std::vector<u8> bytes;
        double time;
    };
    struct Frame {
        u32 number = 0;
        double at = 0;
        std::vector<Value> fields;
    };

    Random random_;
    u32 frames_ = 0;
    std::array<Field, kFields> fields_;
    std::array<u32, kFields> seen_{};
    std::vector<Frame> under_way_;
    std::vector<std::pair<double, std::array<u32, kFields>>> lost_;
};

template <class T>
std::vector<u8> encoded(const T& value) {
    using bodies::write;
    std::vector<u8> bytes;
    Writer w{bytes};
    write(w, value);
    return bytes;
}

}  // namespace coop
