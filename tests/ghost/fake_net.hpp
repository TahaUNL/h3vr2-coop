// One entity in the registries of several machines, by the rules of docs/REP-LAYER.md. Machine 0 is the host: everything
// goes through it, and it puts every change of state and owner in order. What a machine does holds there at once and is
// asked for at the same time. Of a stream field the newest value wins and the last one arrives in the end. A change of owner brings the values that the
// host has to everybody, to the new owner too for fields that he has not written yet; what an old owner sends after that
// does not count.
#pragma once

#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <vector>

#include "fake_game.hpp"
#include "game/ghost/writer.hpp"

namespace coop::ghost::test {

struct Weather {
    double delay = 0.02;  // seconds
    double jitter = 0;    // up to this much more
    double loss = 0;      // of the frames; reliable messages come later instead
};

class FakeNet;

/// The registry of one machine.
class Machine final : public FieldPort {
public:
    struct Value {
        std::vector<u8> bytes;
        double time = 0;
        u64 version = 0;  // the ownership in which it was written, and a counter below: a new owner's values win
    };

    Machine(FakeNet& net, int number) : id(number), net_(net) {}

    Bytes state(rep::FieldId f) override {
        if (auto at = mine.find(f); at != mine.end()) return at->second.bytes;
        auto at = states.find(f);
        return at == states.end() ? Bytes{} : Bytes(at->second);
    }
    Bytes stream(rep::FieldId f) override {
        auto at = streams.find(f);
        return at == streams.end() ? Bytes{} : Bytes(at->second.bytes);
    }
    bool set_state(std::span<const rep::FieldValue>) override;
    bool set_stream(rep::FieldId, Bytes, double time) override;

    const int id;
    std::map<rep::FieldId, std::vector<u8>> states;  // what the host has said
    struct Asked {
        std::vector<u8> bytes;
        int unanswered = 0;
    };
    std::map<rep::FieldId, Asked> mine;
    std::map<rep::FieldId, Value> streams;
    int owner = 0;
    int epoch = 0;
    rep::PlaybackClock clock;
    bool refuses = false;  // every write fails

    // What the features hear.
    std::function<void(rep::FieldId)> on_state, on_stream;
    std::function<void()> on_owner;  // it is somebody else's now

private:
    FakeNet& net_;
};

class FakeNet {
public:
    FakeNet(Random& random, const Weather& w) : weather(w), random_(random) {}

    Machine& join() {
        auto m = std::make_unique<Machine>(*this, int(machines.size()));
        if (!machines.empty()) m->states = machines[0]->states, m->streams = machines[0]->streams, m->owner = owner, m->epoch = epoch;
        for (auto& from : links_) from.emplace_back();
        machines.push_back(std::move(m));
        links_.emplace_back(machines.size());
        requests_.emplace_back();
        answers_.emplace_back();
        if (machines.size() > 1)
            for (auto& [field, value] : machines[0]->streams) links_[0].back().dirty.insert(field);
        return *machines.back();
    }

    /// Only one at a time.
    void claim(Machine& m) {
        m.owner = m.id;
        m.epoch = ++last_epoch_;
        Request r;
        r.claim = true, r.epoch = m.epoch;
        ask(m.id, std::move(r));
    }

    /// `tick`: the frames in which streams are sent.
    void step(double time, bool tick) {
        now = time;
        decide();
        if (tick)
            for (size_t i = 1; i < machines.size(); i++) {
                if (machines[i]->owner == int(i)) send_frame(*machines[i], *machines[0]);
                else send_frame(*machines[0], *machines[i]);
            }
        for (auto& from : links_)
            for (Link& l : from)
                for (size_t k = 0; k < l.frames.size();) {
                    if (l.frames[k].at > now) {
                        k++;
                        continue;
                    }
                    const Frame f = std::move(l.frames[k]);
                    l.frames.erase(l.frames.begin() + i64(k));
                    arrive(l, f);
                }
        for (auto& m : machines) m->clock.advance(now);
    }
    /// Nothing is under way or waits to be sent.
    bool quiet() const {
        for (size_t i = 0; i < machines.size(); i++)
            if (!links_[0][i].dirty.empty() || !links_[i][0].dirty.empty()) return false;
        for (auto& r : requests_)
            if (!r.empty()) return false;
        for (auto& a : answers_)
            if (!a.empty()) return false;
        return true;
    }

    Weather weather;
    std::vector<std::unique_ptr<Machine>> machines;
    int owner = 0, epoch = 0;  // as the host sees it
    double now = 0;
    size_t stream_bytes = 0, state_bytes = 0, stream_values = 0, state_values = 0;  // that the owners have written

private:
    friend class Machine;
    using Fields = std::vector<std::pair<rep::FieldId, std::vector<u8>>>;
    struct Request {
        double at = 0;
        int from = 0;
        bool claim = false;
        int epoch = 0;
        Fields fields;
        std::map<rep::FieldId, Machine::Value> streams;  // of a claim, as the host has them
    };
    struct Frame {
        double at = 0;
        bool lost = false;
        int from = 0, to = 0, epoch = 0;
        double newest = 0;
        std::map<rep::FieldId, Machine::Value> values;
    };
    struct Link {
        std::set<rep::FieldId> dirty;
        std::vector<Frame> frames;
    };

    double travel(int from, int to) { return from == to ? 0 : weather.delay + random_.real(0, 1) * weather.jitter; }
    double reliable(int from, int to, double start, const std::vector<Request>& queue) {
        const double at = start + travel(from, to) + (from != to && random_.chance(weather.loss) ? 0.15 : 0);
        return queue.empty() ? at : std::max(at, queue.back().at);
    }

    void ask(int from, Request r) {
        r.from = from;
        r.at = reliable(from, 0, now, requests_[size_t(from)]);
        requests_[size_t(from)].push_back(std::move(r));
        decide();
    }
    /// The host, and what comes from it.
    void decide() {
        while (true) {
            std::vector<Request>* next = nullptr;
            for (auto& queue : requests_)
                if (!queue.empty() && queue.front().at <= now && (!next || queue.front().at < next->front().at)) next = &queue;
            if (!next) break;
            Request r = std::move(next->front());
            next->erase(next->begin());
            if (r.claim) owner = r.from, epoch = r.epoch, r.streams = machines[0]->streams;
            else if (owner != r.from) continue;
            for (size_t i = 0; i < machines.size(); i++) {
                Request answer = r;
                answer.at = reliable(0, int(i), r.at, answers_[i]);
                answers_[i].push_back(std::move(answer));
            }
        }
        for (size_t i = 0; i < machines.size(); i++)
            while (!answers_[i].empty() && answers_[i].front().at <= now) {
                const Request r = std::move(answers_[i].front());
                answers_[i].erase(answers_[i].begin());
                apply(*machines[i], r);
            }
    }
    void apply(Machine& m, const Request& r) {
        if (r.claim) {
            if (r.from == m.id) {
                for (auto& [field, value] : r.streams) {
                    Machine::Value& known = m.streams[field];
                    if (known.version >= value.version) continue;
                    known = value;
                    if (m.on_stream) m.on_stream(field);
                }
                return;
            }
            m.mine.clear();
            m.streams = r.streams;
            m.owner = r.from, m.epoch = r.epoch;
            links_[0][size_t(r.from)].dirty.clear();
            if (m.id != 0) links_[size_t(m.id)][0].dirty.clear();
            if (m.on_owner) m.on_owner();
            return;
        }
        for (auto& [field, bytes] : r.fields) {
            m.states[field] = bytes;
            if (auto at = m.mine.find(field); r.from == m.id && at != m.mine.end() && --at->second.unanswered == 0) m.mine.erase(at);
        }
        for (auto& [field, bytes] : r.fields)
            if (r.from != m.id && m.on_state) m.on_state(field);
    }

    void send_frame(Machine& from, Machine& to) {
        Link& l = links_[size_t(from.id)][size_t(to.id)];
        Frame f;
        f.from = from.id, f.to = to.id, f.newest = from.owner == from.id ? now : newest_, f.epoch = from.epoch;
        for (rep::FieldId field : l.dirty) f.values[field] = from.streams[field];
        l.dirty.clear();
        f.lost = random_.chance(weather.loss);
        f.at = now + travel(from.id, to.id) + (f.lost ? weather.delay + 0.03 : 0);  // then the sender knows
        l.frames.push_back(std::move(f));
    }
    void arrive(Link& l, const Frame& f) {
        Machine &from = *machines[size_t(f.from)], &to = *machines[size_t(f.to)];
        if (f.lost || f.epoch > to.epoch) {
            if (from.epoch != f.epoch) return;
            for (auto& [field, value] : f.values)
                if (from.streams[field].version == value.version) l.dirty.insert(field);
            return;
        }
        if (f.epoch != to.epoch) return;
        to.clock.arrived(f.newest, now);
        if (to.id == 0) newest_ = std::max(newest_, f.newest);
        for (auto& [field, value] : f.values) {
            Machine::Value& known = to.streams[field];
            if (known.version >= value.version) continue;
            known = value;
            if (to.on_stream) to.on_stream(field);
            if (to.id == 0)
                for (size_t i = 1; i < machines.size(); i++)
                    if (int(i) != f.from) links_[0][i].dirty.insert(field);
        }
    }

    Random& random_;
    std::vector<std::vector<Link>> links_;        // [from][to]
    std::vector<std::vector<Request>> requests_;  // by sender
    std::vector<std::vector<Request>> answers_;   // by receiver
    int last_epoch_ = 0;
    u64 last_version_ = 0;
    double newest_ = 0;  // sample that the host has from the owner
};

inline bool Machine::set_state(std::span<const rep::FieldValue> fields) {
    if (refuses || owner != id) return false;
    FakeNet::Request r;
    for (const rep::FieldValue& f : fields) {
        Asked& a = mine[f.field];
        a.bytes.assign(f.value.begin(), f.value.end());
        a.unanswered++;
        r.fields.emplace_back(f.field, a.bytes);
        net_.state_bytes += f.value.size();
        net_.state_values++;
    }
    net_.ask(id, std::move(r));
    return true;
}

inline bool Machine::set_stream(rep::FieldId field, Bytes value, double time) {
    if (refuses || owner != id) return false;
    Value& v = streams[field];
    if (v.version != 0 && std::equal(value.begin(), value.end(), v.bytes.begin(), v.bytes.end())) return true;
    v.bytes.assign(value.begin(), value.end());
    v.time = time;
    v.version = u64(epoch) << 32 | ++net_.last_version_;
    net_.stream_bytes += value.size();
    net_.stream_values++;
    if (id != 0) net_.links_[size_t(id)][0].dirty.insert(field);
    else
        for (size_t i = 1; i < net_.machines.size(); i++) net_.links_[0][i].dirty.insert(field);
    return true;
}

}  // namespace coop::ghost::test
