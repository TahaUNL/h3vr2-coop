// What the tests of the network layer share: recorded events, numbered messages, simulated time.
#pragma once

#include <algorithm>
#include <memory>
#include <vector>

#include "base/log.hpp"
#include "net/sim_network.hpp"
#include "net/transport.hpp"
#include "testing.hpp"

namespace coop::net {

struct Recorded {
    Delivery delivery;
    bool control;
    std::vector<u8> data;
};

class Recorder : public TransportListener {
public:
    struct Ending {
        CloseCause cause;
        u8 code;
    };
    int opened = 0;
    std::vector<Recorded> messages;
    std::vector<bool> silences;
    std::vector<Ending> endings;
    std::vector<std::vector<u8>> outside;
    std::vector<Endpoint> outside_from;

    void on_open(Connection&) override { opened++; }
    void on_message(Connection&, Delivery d, bool control, Bytes b) override { messages.push_back({d, control, {b.begin(), b.end()}}); }
    void on_silence(Connection&, bool silent) override { silences.push_back(silent); }
    void on_closed(Connection&, CloseCause cause, u8 code) override { endings.push_back({cause, code}); }
    void on_datagram(const Endpoint& from, Bytes b) override {
        outside.emplace_back(b.begin(), b.end());
        outside_from.push_back(from);
    }
};

/// Two machines with one open connection between them.
struct Pair {
    SimNetwork& net;
    Recorder la, lb;  // before the transports, which call them to the end
    std::unique_ptr<Transport> a, b;
    Connection *ab = nullptr, *ba = nullptr;
    Endpoint at_a, at_b;
    double step = 0.01;

    explicit Pair(SimNetwork& network, const TransportConfig& config_a = {}, const TransportConfig& config_b = {}) : net(network) {
        auto sa = net.open(), sb = net.open();
        at_a = sa->local();
        at_b = sb->local();
        a = std::make_unique<Transport>(std::move(sa), config_a, la);
        b = std::make_unique<Transport>(std::move(sb), config_b, lb);
        ab = a->open(at_b, 77, true);
        ba = b->open(at_a, 77, true);
    }

    void tick() {
        net.now += step;
        for (Transport* t : {a.get(), b.get()}) {
            if (!t) continue;
            t->receive(net.now);
            t->flush(net.now);
        }
    }
    /// Lets time pass until `done`. False if it did not happen within `seconds`.
    template <class Done>
    bool until(double seconds, Done&& done) {
        const double end = net.now + seconds;
        while (net.now < end) {
            tick();
            if (done()) return true;
        }
        return false;
    }
    void run(double seconds) {
        until(seconds, [] { return false; });
    }
    /// Lets each side hear the other, as the handshake of a session does.
    void greet() {
        a->announce_silence(0);
        b->announce_silence(0);
        run(0.3);
    }
};

/// A message whose content says which one it is and proves that it is whole.
inline std::vector<u8> numbered(int index, size_t size) {
    std::vector<u8> data(std::max<size_t>(size, 4));
    for (int i = 0; i < 4; i++) data[size_t(i)] = u8(u32(index) >> (8 * i));
    for (size_t i = 4; i < data.size(); i++) data[i] = u8(u32(index) * 31 + i * 7 + (i >> 8));
    return data;
}

/// Its number; -1 and a failure if it is damaged.
inline int number_of(Bytes data) {
    int index = -1;
    if (data.size() >= 4) index = int(u32(data[0]) | u32(data[1]) << 8 | u32(data[2]) << 16 | u32(data[3]) << 24);
    const std::vector<u8> wanted = numbered(index, data.size());
    if (index < 0 || !std::equal(data.begin(), data.end(), wanted.begin(), wanted.end())) {
        CHECK_MSG(false, "a damaged message of %d bytes was delivered", int(data.size()));
        return -1;
    }
    return index;
}

inline std::vector<int> numbers_of(const std::vector<Recorded>& messages, Delivery delivery) {
    std::vector<int> out;
    for (const Recorded& m : messages)
        if (m.delivery == delivery) out.push_back(number_of(m.data));
    return out;
}

inline std::vector<int> count_to(int n) {
    std::vector<int> out(static_cast<size_t>(n));
    for (int i = 0; i < n; i++) out[size_t(i)] = i;
    return out;
}

inline std::vector<int> sorted(std::vector<int> v) {
    std::sort(v.begin(), v.end());
    return v;
}

/// Lines of the network layer's log, instead of printing them.
struct QuietLog {
    static inline int warnings = 0;
    QuietLog() {
        warnings = 0;
        log::set_sink([](log::Level level, const char*) { warnings += level >= log::Level::Warn; });
    }
    ~QuietLog() { log::set_sink(nullptr); }
};

}  // namespace coop::net
