#include "net/sim_network.hpp"

#include <algorithm>
#include <bit>

namespace coop::net {

namespace {

constexpr size_t kIpAndUdpHeader = 28;
// What a system keeps for a socket nobody reads, and what one datagram counts there.
constexpr size_t kSystemBuffer = 425984;
constexpr size_t kDatagramOverhead = 1000;

}  // namespace

SimNetwork::~SimNetwork() {
    for (SimSocket* s : sockets_) s->network_ = nullptr;
}

std::unique_ptr<SimSocket> SimNetwork::open(u16 port) {
    return open_at({next_address_++, port != 0 ? port : next_port_++});
}

std::unique_ptr<SimSocket> SimNetwork::open_at(const Endpoint& at) {
    if (socket_at(at)) return nullptr;
    std::unique_ptr<SimSocket> s(new SimSocket(this, at));
    sockets_.push_back(s.get());
    machine(at.address);
    return s;
}

SimSocket* SimNetwork::socket_at(const Endpoint& at) {
    for (SimSocket* s : sockets_)
        if (s->local_ == at) return s;
    return nullptr;
}

void SimNetwork::set_quality(u32 address, const LinkQuality& q) { machine(address).quality = q; }

void SimNetwork::cut(u32 address, bool outgoing, bool incoming) {
    machine(address).cut_out = outgoing;
    machine(address).cut_in = incoming;
}

void SimNetwork::set_offline(u32 address, bool offline, bool kills_sockets) {
    machine(address).offline = offline;
    if (offline && kills_sockets)
        for (SimSocket* s : sockets_)
            if (s->local_.address == address) s->dead_ = true;
}

void SimNetwork::move(u32 from, u32 to) {
    machines_[to] = machines_[from];
    machines_.erase(from);
    for (SimSocket* s : sockets_) {
        if (s->local_.address != from) continue;
        s->local_.address = to;
        s->coming_.clear();
    }
}

void SimNetwork::forget_worst_waits() {
    for (auto& [address, m] : machines_) m.up.worst_wait = m.down.worst_wait = 0;
}

double SimNetwork::Queue::pass(double at, size_t size) {
    if (pipe.bytes_per_second <= 0) return at;
    const double start = std::max(at, free_at);
    if (start - at > pipe.queue_seconds) return -1;
    worst_wait = std::max(worst_wait, start - at);
    bytes += double(size);
    return free_at = start + double(size) / pipe.bytes_per_second;
}

std::vector<u8> SimNetwork::spare_buffer() {
    std::vector<u8> b;
    if (spare_.empty()) {
        b.reserve(2048);
    } else {
        b = std::move(spare_.back());
        spare_.pop_back();
    }
    return b;
}

void SimNetwork::send(SimSocket& from, Bytes datagram, const Endpoint& to) {
    // An address that ends with ones is everybody in that network: 10.0.3.255 all of 10.0.0.0/22.
    if (const int ones = std::countr_one(to.address); ones >= 8) {
        if (to.address == kBroadcast && machine(from.local_.address).behind_a_vpn) return;
        for (SimSocket* s : sockets_)
            if (s != &from && s->local_.port == to.port && (u64(s->local_.address ^ to.address) >> ones) == 0 && !machine(s->local_.address).deaf_to_broadcasts)
                carry(from, datagram, *s);
    } else if (SimSocket* s = socket_at(to)) {
        carry(from, datagram, *s);
    }
}

void SimNetwork::carry(SimSocket& from, Bytes datagram, SimSocket& to) {
    counters_.sent++;
    Machine &sender = machine(from.local_.address), &receiver = machine(to.local_.address);
    const LinkQuality& q = sender.quality ? *sender.quality : receiver.quality ? *receiver.quality : quality;
    const size_t size = datagram.size() + kIpAndUdpHeader;

    const double left = sender.up.pass(now, size);
    if (left < 0) {
        counters_.overflowed++;
        return;
    }
    sender.in_burst = q.burst > 0 && (sender.in_burst ? !random_.chance(q.burst_end) : random_.chance(q.burst));
    const bool lost = random_.chance(sender.in_burst ? std::max(q.loss, q.burst_loss) : q.loss);
    if (lost || sender.cut_out || receiver.cut_in || receiver.offline) {
        counters_.lost++;
        return;
    }
    const int copies = random_.chance(q.duplicate) ? 2 : 1;
    counters_.duplicated += copies - 1;
    for (int i = 0; i < copies; i++) {
        double at = left + random_.between(q.min_latency, q.max_latency);
        if (q.late > 0 && random_.chance(q.late)) at += q.late_by;
        at = receiver.down.pass(at, size);
        if (at < 0) {
            counters_.overflowed++;
            continue;
        }
        Datagram d{at, order_++, from.local_, spare_buffer()};
        d.bytes.assign(datagram.begin(), datagram.end());
        if (q.damage > 0 && random_.chance(q.damage) && !d.bytes.empty()) {
            counters_.damaged++;
            d.bytes[size_t(random_.below(int(d.bytes.size())))] ^= u8(1u << random_.below(8));
        }
        to.coming_.push_back(std::move(d));
        std::push_heap(to.coming_.begin(), to.coming_.end(), [](const Datagram& a, const Datagram& b) {
            return a.at != b.at ? a.at > b.at : a.order > b.order;
        });
    }
}

SimSocket::~SimSocket() {
    if (network_) std::erase(network_->sockets_, this);
}

/// Moves what has arrived by now into the system's buffer; what does not fit is lost.
void SimSocket::arrive() {
    while (!coming_.empty() && coming_.front().at <= network_->now) {
        std::pop_heap(coming_.begin(), coming_.end(), [](const SimNetwork::Datagram& a, const SimNetwork::Datagram& b) {
            return a.at != b.at ? a.at > b.at : a.order > b.order;
        });
        const size_t cost = coming_.back().bytes.size() + kDatagramOverhead;
        if (waiting_cost_ + cost > kSystemBuffer) {
            network_->counters_.unread++;
            network_->spare_.push_back(std::move(coming_.back().bytes));
        } else {
            waiting_cost_ += cost;
            waiting_.push_back(std::move(coming_.back()));
        }
        coming_.pop_back();
    }
}

bool SimSocket::receive(std::span<u8> into, size_t& length, Endpoint& from) {
    if (!network_ || dead_) return false;
    while (true) {
        if (next_waiting_ == waiting_.size()) {
            waiting_.clear();
            next_waiting_ = 0;
            arrive();
            if (waiting_.empty()) return false;
        }
        SimNetwork::Datagram& d = waiting_[next_waiting_++];
        waiting_cost_ -= d.bytes.size() + kDatagramOverhead;
        const bool fits = d.bytes.size() <= into.size();
        if (fits) {
            std::copy(d.bytes.begin(), d.bytes.end(), into.begin());
            length = d.bytes.size();
            from = d.from;
        }
        network_->spare_.push_back(std::move(d.bytes));
        if (fits) return true;
    }
}

SendStatus SimSocket::send(Bytes datagram, const Endpoint& to) {
    if (!network_ || dead_ || network_->machine(local_.address).offline) return SendStatus::Down;
    network_->send(*this, datagram, to);
    return SendStatus::Sent;
}

bool SimSocket::reopen() {
    if (!network_) return false;
    dead_ = false;
    coming_.clear();
    waiting_.clear();
    next_waiting_ = 0;
    waiting_cost_ = 0;
    if (new_port_on_reopen) local_.port = network_->next_port_++;
    reopened++;
    return true;
}

}  // namespace coop::net
