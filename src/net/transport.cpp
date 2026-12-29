// A connected datagram after its header: u32 token | u16 packet number | chunks. A chunk begins with
// a byte: kind in the low four bits, flags above.
//
//   Ack           see packet_log.hpp
//   Unreliable    length | bytes
//   Sequenced     length | bytes             order: the packet number
//   Ordered       u16 sequence | [u16 index | u16 count] | length | bytes
//   Unordered     u16 sequence | [u16 index | u16 count] | length | bytes
//   Notice        u16 number | varint seconds     "you may not hear from me for so long"
//   Close         u8 code
//
// Lengths are varints. index and count are there when the Fragment flag is set.
#include "net/transport.hpp"

#include <algorithm>
#include <cmath>

#include "base/log.hpp"
#include "base/mutation.hpp"

namespace coop::net {

namespace {

enum Chunk : u8 { kAck = 1, kUnreliable, kSequenced, kOrdered, kUnordered, kNotice, kClose };
constexpr u8 kKindBits = 0x0F;
constexpr u8 kControlFlag = 0x10;
constexpr u8 kFragmentFlag = 0x20;

constexpr int kMostPerReceive = 4096;
constexpr int kMostClosedAnswers = 16;
constexpr size_t kMostLive = 64 * 1024;
constexpr double kFirstPatience = 0.3;    // before the round trip is known
constexpr double kLongestPatience = 2;
constexpr double kLongestProbeWait = 1;
constexpr double kLateAck = 0.02;         // an acknowledgement waits this long for company
constexpr int kAcksAtOnce = 4;            // … unless so many are due
constexpr double kAway = 1;               // silence after which nothing live is sent any more
constexpr double kGrace = 5;              // after standing still: how long the others have to speak up
constexpr double kElsewhere = 60;         // silence after which the other side may have begun anew at another address
constexpr double kUsableWait = 0.2;       // a round trip with longer waits in it is no measurement
constexpr double kRepairAfter = 4;        // silence from everybody until the socket is opened again; then twice as long …
constexpr double kRepairAtLeast = 30;     // … up to this
constexpr int kGoodbyes = 5;
constexpr double kGoodbyePause = 0.1;

size_t length_size(size_t n) { return n < 128 ? 1 : 2; }
size_t chunk_size(const Unit& u) { return 3u + (u.count > 0 ? 4u : 0u) + length_size(u.length) + u.length; }

/// How long an answer may take.
double patience_for(double round_trip, double deviation) {
    if (round_trip == 0) return kFirstPatience;
    return std::clamp(round_trip + std::max(4 * deviation, round_trip / 8 + 0.01), 0.03, kLongestPatience);
}

}  // namespace

// ------------------------------------------------------------------------------- connection

size_t Connection::live_budget() const {
    if (state_ != State::Open || silence_ > kAway) return 0;
    // Each datagram carries at most 1160 of the 1228 bytes that it costs.
    const double left = (rate_.live() - double(live_.size())) * 0.94 - 50;
    return left > 0 ? size_t(left) : 0;
}

LinkStats Connection::stats() const {
    LinkStats s = totals_;
    s.round_trip = path_;
    s.rate = rate_.rate();
    s.silence = silence_;
    s.queued = queued_;
    return s;
}

// ------------------------------------------------------------------------------- life

Transport::Transport(std::unique_ptr<DatagramSocket> socket, const TransportConfig& config, TransportListener& listener)
    : socket_(std::move(socket)), config_(config), listener_(listener) {}

Transport::~Transport() {
    for (auto& c : connections_)
        for (int i = 0; i < 3; i++) say_goodbye(*c);
}

Connection* Transport::find(u32 token) {
    for (auto& c : connections_)
        if (c->token_ == token) return c.get();
    return nullptr;
}

const Transport::Ended* Transport::find_ended(u32 token) const {
    for (const Ended& e : ended_)
        if (e.token == token) return &e;
    return nullptr;
}

Connection* Transport::open(const Endpoint& remote, u32 token, bool known_to_remote) {
    if (find(token) || (find_ended(token) && !COOP_MUT("token_used_twice"))) return nullptr;
    connections_.push_back(std::make_unique<Connection>(token, remote, !known_to_remote, config_.rate));
    Connection& c = *connections_.back();
    c.last_sent_at_ = clock_;
    if (announced_silence_ > 0) {
        c.notice_ = 1;
        c.notice_seconds_ = u32(announced_silence_);
        c.notice_state_ = Connection::Notice::Unconfirmed;
    }
    return &c;
}

void Transport::remove(Connection& c) {
    c.state_ = Connection::State::Closed;
    remember_ended(c.token_, c.code_);
    auto it = std::find_if(connections_.begin(), connections_.end(), [&](const auto& p) { return p.get() == &c; });
    gone_.push_back(std::move(*it));
    connections_.erase(it);
}

/// Ends a connection that this side did not want to end.
void Transport::finish(Connection& c, CloseCause cause, u8 code) {
    if (cause == CloseCause::Lost || cause == CloseCause::Overrun || cause == CloseCause::BadData)
        for (int i = 0; i < 2; i++) say_goodbye(c);
    const bool wanted = c.state_ == Connection::State::Closing || c.state_ == Connection::State::Leaving;
    remove(c);
    if (!wanted) listener_.on_closed(c, cause, code);
}

void Transport::close(Connection& c, u8 code, bool now) {
    if (c.state_ == Connection::State::Closed) return;
    c.code_ = code;
    c.live_.clear();
    c.live_sizes_.clear();
    if (now || c.mute_) {
        for (int i = 0; i < 3; i++) say_goodbye(c);
        remove(c);
    } else if (c.state_ == Connection::State::Expected || c.state_ == Connection::State::Open) {
        c.state_ = Connection::State::Closing;
        c.close_by_ = clock_ + config_.linger;
    }
}

void Transport::hurry_goodbyes() {
    for (auto& c : connections_) {
        if (c->state_ != Connection::State::Closing && c->state_ != Connection::State::Leaving) continue;
        if (COOP_MUT("goodbye_waits_its_turn") && c->queued_ > 0) continue;
        say_goodbye(*c);
    }
}

void Transport::advance(double now) {
    if (!started_) {
        started_ = true;
        now_ = last_receive_ = receive_before_ = now;
    }
    const double passed = COOP_MUT("own_pause_counts") ? now - now_ : std::clamp(now - now_, 0.0, kLongestStep);
    now_ = now;
    clock_ += passed;
    int heard = 0;  // to the others hardly anything is sent
    for (auto& c : connections_) heard += !c->mute_ && c->silence_ <= kAway;
    for (auto& p : connections_) {
        Connection& c = *p;
        c.silence_ += passed;
        if (c.cut_off_ && !COOP_MUT("own_outage_counts")) c.excused_ += passed;
        c.rate_.set_sharers(std::max(heard, 1));
        c.rate_.refill(passed, c.queues_[0].next_to_send() || c.queues_[1].next_to_send());
        Connection::Meter &m = c.meter_, &last = c.last_;
        m.seconds += passed;
        if (m.seconds < 1) continue;
        c.totals_.bytes_out = m.bytes_out / m.seconds;
        c.totals_.bytes_in = m.bytes_in / m.seconds;
        for (auto [sum, fresh] : {std::pair{&last.arrived, m.arrived}, {&last.lost, m.lost}, {&last.expected_in, m.expected_in}, {&last.got_in, m.got_in}})
            *sum = *sum * 0.7 + fresh;
        const double sent = last.arrived + last.lost;
        c.totals_.loss_out = sent > 0.5 ? std::clamp(last.lost / sent, 0.0, 1.0) : 0;
        c.totals_.loss_in = last.expected_in > 0.5 ? std::clamp(1 - last.got_in / last.expected_in, 0.0, 1.0) : 0;
        m = {};
    }
}

// ------------------------------------------------------------------------------- in

void Transport::receive(double now) {
    gone_.clear();
    advance(now);
    receive_before_ = last_receive_;
    last_receive_ = now;
    const double gap = now - receive_before_;
    stood_still_ = gap > config_.lost_after;
    if (gap > kLongestStep)
        for (auto& c : connections_) c->trusted_from_ = c->next_packet_;
    closed_answers_ = 0;
    size_t length = 0;
    Endpoint from;
    for (int i = 0; i < kMostPerReceive && socket_->receive(in_, length, from); i++) handle_datagram(from, {in_.data(), length});
    check_silence();
}

void Transport::handle_datagram(const Endpoint& from, Bytes datagram) {
    const std::optional<wire::Kind> kind = wire::open(datagram);
    if (!kind) return;
    heard_at_ = clock_;
    repair_after_ = kRepairAfter;
    const Bytes body = datagram.subspan(wire::kHeader);
    switch (*kind) {
        case wire::Kind::Message: listener_.on_datagram(from, body); break;
        case wire::Kind::Closed: {
            Reader r(body);
            const u32 token = r.u32();
            const u8 code = r.u8();
            Connection* c = r.ok() ? find(token) : nullptr;
            if (!c) break;
            // Not to know somebody is easy: at an address that the other side had once it can be a stranger who says it.
            const bool stranger = code == 0 && from != c->remote_ && c->silence_ < kElsewhere && !COOP_MUT("believes_a_stranger");
            if (!stranger) finish(*c, code ? CloseCause::Remote : CloseCause::Forgotten, code);
            break;
        }
        case wire::Kind::Connected: handle_connected(from, datagram); break;
    }
}

void Transport::handle_connected(const Endpoint& from, Bytes datagram) {
    Reader r(datagram.subspan(wire::kHeader));
    const u32 token = r.u32();
    const u16 low = r.u16();
    if (!r.ok()) return;
    Connection* found = find(token);
    if (!found) {
        // A goodbye without a connection takes back what was sent before it to open one.
        if ((r.u8() & kKindBits) == kClose && !find_ended(token)) remember_ended(token, 0);
        send_closed(from, token);
        return;
    }
    Connection& c = *found;
    c.meter_.bytes_in += double(datagram.size() + wire::kIpOverhead);
    c.totals_.datagrams_in++;

    const u64 before = c.received_.newest();
    const i64 wide = widen(low, before + 1);
    if (wide < 1) return;
    const u64 number = u64(wide);
    if (!c.received_.add(number) && !COOP_MUT("packets_repeat")) return;
    c.meter_.got_in++;
    if (number > before) {
        c.meter_.expected_in += double(number - before);
        c.newest_since_ = receive_before_;
        if (from != c.remote_ && !COOP_MUT("address_is_fixed")) c.remote_ = from;
    }
    sign_of_life(c);
    // A hole in the numbers: the other side should hear about it soon.
    const int due_before = c.ack_due_;
    read_chunks(c, number, r);
    if (c.ack_due_ > due_before && number != before + 1) c.ack_due_ += kAcksAtOnce;
}

void Transport::sign_of_life(Connection& c) {
    if (c.silence_ > kAway) {
        c.trusted_from_ = c.next_packet_;
        c.probes_ = 0;
        c.last_asking_at_ = -1e9;
        if (c.silent_) c.rate_.restart();
    }
    // What was sent while this machine stood still does not say that the other one is still there.
    if (!stood_still_) {
        c.silence_ = c.excused_ = 0;
        if (c.silent_) {
            c.silent_ = false;
            listener_.on_silence(c, false);
        }
    }
    if (c.state_ == Connection::State::Expected) {
        c.state_ = Connection::State::Open;
        c.mute_ = false;
        listener_.on_open(c);
    }
}

void Transport::read_chunks(Connection& c, u64 number, Reader& r) {
    bool asks = false;
    while (r.remaining() > 0 && c.state_ != Connection::State::Closed) {
        const u8 head = r.u8();
        bool good = true;
        switch (head & kKindBits) {
            case kAck: good = read_ack(c, r); break;
            case kUnreliable:
            case kSequenced:
            case kOrdered:
            case kUnordered:
                asks = true;
                good = read_message(c, number, head, r);
                break;
            case kNotice: {
                asks = true;
                const u16 notice = r.u16();
                const double seconds = double(r.varint());
                good = r.ok();
                if (good && i16(u16(notice - c.remote_notice_)) > 0 && !COOP_MUT("notice_ignored")) {
                    c.remote_notice_ = notice;
                    c.allowed_silence_ = std::min(seconds, config_.longest_notice);
                }
                break;
            }
            case kClose: {
                const u8 code = r.u8();
                if (!r.ok()) return;
                finish(c, code ? CloseCause::Remote : CloseCause::Forgotten, code);
                send_closed(c.remote_, c.token_);  // it need not say so again
                return;
            }
            default: good = false;
        }
        if (!good) {
            COOP_WARN("net: impossible data from a connected machine (chunk %u); closing", unsigned(head));
            finish(c, CloseCause::BadData, 0);
            return;
        }
    }
    if (asks && c.ack_due_++ == 0) c.ack_due_since_ = clock_;
}

bool Transport::read_message(Connection& c, u64 number, u8 head, Reader& r) {
    const u8 kind = head & kKindBits;
    const bool reliable = kind == kOrdered || kind == kUnordered;
    Unit unit;
    unit.control = (head & kControlFlag) != 0;
    const u16 sequence = reliable ? r.u16() : u16(0);
    if (head & kFragmentFlag) {
        unit.index = r.u16();
        unit.count = r.u16();
        if (!reliable || unit.count < 2 || unit.index >= unit.count) return false;
    }
    const Bytes bytes = r.blob(wire::kMaxDatagram);
    if (!r.ok()) return false;
    if (unit.count > 0) {
        const bool last = unit.index + 1 == unit.count;
        if (bytes.empty() || (last ? bytes.size() > kFragmentSize : bytes.size() != kFragmentSize)) return false;
        const size_t before_last = size_t(unit.count - 1) * kFragmentSize;
        if (before_last >= config_.max_message || (last && before_last + bytes.size() > config_.max_message)) return false;
    } else if (reliable && bytes.size() > config_.max_message) {
        return false;
    }

    const auto deliver_as = [&](Delivery delivery) {
        return [this, &c, delivery](Bytes message, bool control) {
            if (c.state_ == Connection::State::Open) listener_.on_message(c, delivery, control, message);
            return c.state_ != Connection::State::Closed;
        };
    };
    Taken taken = Taken::Yes;
    switch (kind) {
        case kUnreliable: deliver_as(Delivery::Unreliable)(bytes, unit.control); break;
        case kSequenced:
            if (number < c.newest_sequenced_ && !COOP_MUT("sequenced_goes_back")) break;
            c.newest_sequenced_ = number;
            deliver_as(Delivery::Sequenced)(bytes, unit.control);
            break;
        case kOrdered: taken = c.ordered_.take(sequence, unit, bytes, c.pool_, config_.max_message, deliver_as(Delivery::ReliableOrdered)); break;
        default: taken = c.unordered_.take(sequence, unit, bytes, c.pool_, config_.max_message, deliver_as(Delivery::ReliableUnordered)); break;
    }
    return taken != Taken::Bad;
}

bool Transport::read_ack(Connection& c, Reader& r) {
    const i64 newest = widen(r.u16(), c.next_packet_);
    const double waited_there = double(r.varint()) / 1000;
    const size_t runs = r.u8();
    if (!r.ok() || newest < 1 || u64(newest) >= c.next_packet_) return false;

    const SentPacket* first = c.sent_.find(u64(newest));
    const bool is_news = first && first->state == SentPacket::State::Flying && first->number >= c.trusted_from_;
    const double sent_at = first ? first->sent_at : 0;
    u64 at = u64(newest), left = ReceivedPackets::kWindow;
    for (size_t i = 0; i < runs; i++) {
        const u64 missing = i > 0 ? r.varint() : 0;
        const u64 got = r.varint();
        if (!r.ok() || got == 0 || missing > left || got > left - missing || missing + got > at) return false;
        left -= missing + got;
        at -= missing;
        for (u64 k = 0; k < got; k++, at--)
            if (SentPacket* p = c.sent_.find(at)) arrived(c, *p);
    }
    const double waited_here = now_ - receive_before_;
    if (is_news && waited_there <= kUsableWait && waited_here <= kUsableWait) measured(c, clock_ - sent_at, waited_there + waited_here);
    c.largest_arrived_ = std::max(c.largest_arrived_, u64(newest));
    c.rate_.feedback(clock_, u64(newest), c.next_packet_);
    return true;
}

void Transport::measured(Connection& c, double round_trip, double waited) {
    round_trip = std::max(round_trip, 1e-6);
    const double path = std::max(0.0, round_trip - waited / 2);
    if (c.round_trip_ == 0) {
        c.round_trip_ = round_trip;
        c.deviation_ = round_trip / 2;
        c.path_ = path;
    } else {
        c.deviation_ += (std::fabs(round_trip - c.round_trip_) - c.deviation_) / 4;
        c.round_trip_ += (round_trip - c.round_trip_) / 8;
        c.path_ += (path - c.path_) / 8;
    }
    c.rate_.measured(clock_, round_trip, waited);
}

void Transport::arrived(Connection& c, SentPacket& p) {
    if (p.state == SentPacket::State::Arrived) return;
    if (p.state == SentPacket::State::Flying) {
        c.in_flight_ -= p.size;
        c.bulk_in_flight_ -= p.bulk;
        c.meter_.arrived++;
        c.probes_ = 0;
        if (p.number >= c.trusted_from_) c.rate_.arrived(p.size);
    } else if (p.state == SentPacket::State::Lost) {  // it was only late
        c.meter_.arrived++;
        c.meter_.lost--;
    }
    p.state = SentPacket::State::Arrived;
    if (p.acknowledged > 0) c.received_.ack_arrived(p.acknowledged);
    if (p.notice == c.notice_ && c.notice_state_ == Connection::Notice::Unconfirmed) c.notice_state_ = Connection::Notice::Confirmed;
    c.sent_.each_unit(p, [&](const UnitRef& u) { c.queued_ -= c.queues_[u.queue].arrived(u.sequence, c.pool_); });
}

void Transport::lost(Connection& c, SentPacket& p) {
    p.state = SentPacket::State::Lost;
    c.in_flight_ -= p.size;
    c.bulk_in_flight_ -= p.bulk;
    c.meter_.lost++;
    if (p.number >= c.trusted_from_) c.rate_.lost();
    c.sent_.each_unit(p, [&](const UnitRef& u) { c.queues_[u.queue].lost(u.sequence, p.number); });
}

/// A packet is lost when a later one has arrived and its own answer is overdue.
void Transport::find_lost(Connection& c) {
    const double patience = patience_for(c.round_trip_, c.deviation_);
    for (; c.oldest_flying_ < c.next_packet_; c.oldest_flying_++) {
        SentPacket* p = c.sent_.find(c.oldest_flying_);
        if (!p || p->state != SentPacket::State::Flying) continue;
        if (p->number > c.largest_arrived_ || clock_ - p->sent_at < patience) break;
        lost(c, *p);
    }
    // Everything waits for the oldest unit. If its packet is settled and it is still here, that was missed.
    for (SendQueue& q : c.queues_) {
        const Unit* oldest = q.oldest_flying();
        if (!oldest || COOP_MUT("units_are_orphaned")) continue;
        const SentPacket* p = c.sent_.find(oldest->packet);
        if (!p || p->state != SentPacket::State::Flying) q.oldest_is_lost();
    }
}

void Transport::check_silence() {
    visiting_.clear();
    for (auto& c : connections_) visiting_.push_back(c.get());
    for (Connection* c : visiting_) {
        if (c->state_ == Connection::State::Closed || c->mute_) continue;
        if (c->overrun_) {
            finish(*c, CloseCause::Overrun, 0);
            continue;
        }
        if (stood_still_) c->silence_ = std::max(c->silence_, config_.lost_after - std::min(kGrace, config_.lost_after / 2));
        if (!c->silent_ && c->silence_ > config_.silent_after) {
            c->silent_ = true;
            listener_.on_silence(*c, true);
        }
        const double patience = std::max(config_.lost_after, c->allowed_silence_);
        if (c->state_ != Connection::State::Closed && (c->silence_ - c->excused_ > patience || c->silence_ > std::max(patience, config_.own_outage)))
            finish(*c, CloseCause::Lost, 0);
    }
}

// ------------------------------------------------------------------------------- out

SendResult Transport::send(Connection& c, Bytes message, Delivery delivery, bool control) {
    if (c.state_ != Connection::State::Expected && c.state_ != Connection::State::Open) return SendResult::NotConnected;
    const u8 flag = control ? kControlFlag : u8(0);
    if (delivery == Delivery::Unreliable || delivery == Delivery::Sequenced) {
        if (message.size() > kMaxUnreliable) return SendResult::TooLarge;
        if (c.live_.size() + message.size() > kMostLive) return SendResult::QueueFull;
        Writer w(c.live_);
        w.u8(u8((delivery == Delivery::Unreliable ? kUnreliable : kSequenced) | flag));
        w.blob(message, kMaxUnreliable);
        c.live_sizes_.push_back(u16(w.size()));
        return SendResult::Ok;
    }

    if (message.size() > config_.max_message) return SendResult::TooLarge;
    const size_t count = message.size() <= kFragmentSize ? 1 : (message.size() + kFragmentSize - 1) / kFragmentSize;
    const size_t cost = message.size() + count * Unit{}.cost();
    if (c.queued_ + cost > config_.max_queued && !COOP_MUT("queue_without_limit")) {
        c.overrun_ = true;
        return SendResult::QueueFull;
    }
    c.queued_ += cost;
    for (size_t i = 0; i < count; i++) {
        const Bytes part = message.subspan(i * kFragmentSize, std::min(kFragmentSize, message.size() - i * kFragmentSize));
        Unit unit;
        unit.length = u16(part.size());
        unit.index = u16(i);
        unit.count = count > 1 ? u16(count) : u16(0);
        unit.control = control;
        unit.data = c.pool_.take(part.size());
        std::copy(part.begin(), part.end(), unit.data);
        c.queues_[delivery == Delivery::ReliableOrdered ? 0 : 1].push(unit);
    }
    return SendResult::Ok;
}

void Transport::send_outside(const Endpoint& to, Bytes message) {
    std::array<u8, wire::kMaxDatagram> memory;
    Writer w = wire::begin(memory, wire::Kind::Message);
    w.raw(message);
    if (w.ok()) to_socket(wire::seal(memory, w), to);
}

void Transport::send_closed(const Endpoint& to, u32 token) {
    if (closed_answers_++ >= kMostClosedAnswers || COOP_MUT("unknown_stays_silent")) return;
    const Ended* ended = COOP_MUT("code_forgotten") ? nullptr : find_ended(token);
    std::array<u8, wire::kHeader + 5> memory;
    Writer w = wire::begin(memory, wire::Kind::Closed);
    w.u32(token);
    w.u8(ended && ended->code ? ended->code : last_word_);
    to_socket(wire::seal(memory, w), to);
}

void Transport::announce_silence(double seconds) {
    announced_silence_ = std::ceil(std::clamp(seconds, 0.0, config_.longest_notice));
    for (auto& c : connections_) {
        if (c->state_ != Connection::State::Expected && c->state_ != Connection::State::Open) continue;
        c->notice_++;
        c->notice_seconds_ = u32(announced_silence_);
        c->notice_state_ = Connection::Notice::Unconfirmed;
        for (int i = 0; i < 3 && !c->mute_; i++) {
            begin_packet(*c);
            send_packet(*c);
        }
    }
}

/// First what cannot wait, of every connection; then the rest. So nobody waits for somebody else's
/// large transfer when the socket is full. Who comes first changes each time: a full queue on the way
/// always drops the last ones.
void Transport::flush(double now) {
    advance(now);
    blocked_ = false;
    visiting_.clear();
    for (auto& c : connections_) visiting_.push_back(c.get());
    const size_t count = visiting_.size();
    for (int pass = 0; pass < 2; pass++) {
        for (size_t i = 0; i < count && !blocked_; i++) {
            const size_t index = (first_to_flush_ + i) % count;
            Connection& c = *visiting_[index];
            if (c.mute_ || c.state_ == Connection::State::Closed) continue;
            if (pass == 0) flush_live(c);
            else flush_rest(c);
            if (blocked_) first_to_flush_ = index + 1;
        }
    }
    if (!blocked_ && !COOP_MUT("always_the_same_order")) first_to_flush_++;
    for (Connection* c : visiting_) {  // what did not go out is stale in the next frame
        c->live_.clear();
        c->live_sizes_.clear();
    }
    packet_open_ = false;
    repair_socket();
}

void Transport::flush_live(Connection& c) {
    find_lost(c);
    if (c.live_sizes_.empty()) return;
    size_t at = 0;
    for (const u16 size : c.live_sizes_) {
        if (COOP_MUT("one_message_per_datagram") && packet_open_ && !send_packet(c)) return;
        if (!make_room(c, size)) return;
        w_.raw(Bytes(c.live_).subspan(at, size));
        packet_.state = SentPacket::State::Flying;
        packet_live_ += size;
        at += size;
    }
    send_units(c, true);
    if (packet_open_) send_packet(c);
    if (c.rate_.live() <= 0) c.rate_.was_limited();
}

void Transport::flush_rest(Connection& c) {
    if (c.state_ == Connection::State::Closing && ((c.queues_[0].empty() && c.queues_[1].empty()) || clock_ >= c.close_by_))
        c.state_ = Connection::State::Leaving;
    if (c.state_ == Connection::State::Leaving) {
        if (c.goodbyes_ > 0 && clock_ - c.last_sent_at_ < kGoodbyePause) return;
        if (c.goodbyes_ >= kGoodbyes) remove(c);
        else say_goodbye(c);
        return;
    }

    send_units(c, false);
    if (packet_open_ && !send_packet(c)) return;
    probe(c);
    if (blocked_) return;

    const bool ack = c.ack_due_ >= kAcksAtOnce || (c.ack_due_ > 0 && clock_ - c.ack_due_since_ >= kLateAck - 1e-6);
    const bool notice = c.notice_state_ == Connection::Notice::Unconfirmed && clock_ - c.last_sent_at_ >= kGoodbyePause;
    if (ack || notice || clock_ - c.last_sent_at_ >= config_.keep_alive) {
        begin_packet(c);
        send_packet(c);
    }
}

/// Sends reliable units as far as the rate and the window allow.
void Transport::send_units(Connection& c, bool only_into_open_packet) {
    while (!blocked_) {
        u8 queue = c.turn_;
        std::optional<u64> sequence = c.queues_[queue].next_to_send();
        if (!sequence) sequence = c.queues_[queue ^= 1].next_to_send();
        if (!sequence) return;
        const double in_packet = packet_open_ ? double(w_.size()) : 0, bulk_in_packet = packet_open_ ? packet_bulk_ : 0;
        const bool full = c.rate_.full(c.in_flight_ + in_packet, c.bulk_in_flight_ + bulk_in_packet);
        if ((c.rate_.bulk() <= in_packet || full) && !COOP_MUT("no_pacing")) {
            c.rate_.was_limited();
            return;
        }
        const size_t size = chunk_size(c.queues_[queue].at(*sequence));
        if (only_into_open_packet && (!packet_open_ || w_.room() < size)) return;
        if (!make_room(c, size)) return;
        write_unit(c, queue, *sequence);
        c.turn_ = queue ^ 1;
    }
}

void Transport::write_unit(Connection& c, u8 queue, u64 sequence) {
    const Unit& unit = c.queues_[queue].at(sequence);
    w_.u8(u8((queue == 0 ? kOrdered : kUnordered) | (unit.control ? kControlFlag : 0) | (unit.count > 0 ? kFragmentFlag : 0)));
    w_.u16(u16(sequence));
    if (unit.count > 0) {
        w_.u16(unit.index);
        w_.u16(unit.count);
    }
    w_.blob(unit.bytes(), kFragmentSize);
    packet_bulk_ += double(chunk_size(unit));
    packet_.state = SentPacket::State::Flying;
    c.sent_.add_unit({sequence, queue});
    if (c.queues_[queue].sent(sequence, packet_.number)) c.totals_.resent++;
}

/// When something reliable is under way and nothing at all comes back, one datagram of it is sent
/// again, whatever the rate says; the waiting grows each time.
void Transport::probe(Connection& c) {
    if (c.queues_[0].empty() && c.queues_[1].empty()) return;
    const double wait = std::min(patience_for(c.round_trip_, c.deviation_) * double(1 << std::min(c.probes_, 6)), kLongestProbeWait);
    if (clock_ - c.last_asking_at_ < wait) return;
    c.probes_++;
    for (SendQueue& q : c.queues_) q.repeat_oldest(16);
    begin_packet(c);
    for (u8 queue : {u8(0), u8(1)})
        while (std::optional<u64> s = c.queues_[queue].next_to_send()) {
            if (w_.room() < chunk_size(c.queues_[queue].at(*s))) break;
            write_unit(c, queue, *s);
        }
    send_packet(c);
}

void Transport::begin_empty_packet(Connection& c) {
    w_ = wire::begin(out_, wire::Kind::Connected);
    w_.u32(c.token_);
    w_.u16(u16(c.next_packet_));
    packet_ = SentPacket{};
    packet_.number = c.next_packet_;
    packet_.state = SentPacket::State::Light;
    packet_.first_unit = c.sent_.units_end();
    packet_open_ = true;
    packet_live_ = packet_bulk_ = 0;
}

/// A packet with what every one of them carries when there is something to say.
void Transport::begin_packet(Connection& c) {
    begin_empty_packet(c);
    if (c.ack_due_ > 0) {
        w_.u8(kAck);
        c.received_.write_ack(w_, u32(std::clamp(now_ - c.newest_since_, 0.0, 60.0) * 1000));
        packet_.acknowledged = c.received_.newest();
    }
    if (c.notice_state_ == Connection::Notice::Unconfirmed) {
        w_.u8(kNotice);
        w_.u16(c.notice_);
        w_.varint(c.notice_seconds_);
        packet_.notice = c.notice_;
        packet_.state = SentPacket::State::Flying;
    }
}

/// False: the socket did not take it. What was reliable in it will be sent again.
bool Transport::send_packet(Connection& c) {
    packet_open_ = false;
    const Bytes datagram = wire::seal(out_, w_);
    const SendStatus status = to_socket(datagram, c.remote_);
    if (status != SendStatus::Busy) c.cut_off_ = status == SendStatus::Down;
    // (Whether that one can be reached says nothing about the network on the way to him.)
    if (c.silent_ && !also_at_.empty()) socket_->send(datagram, also_at_[also_turn_++ % also_at_.size()]);
    SentPacket& slot = c.sent_.slot(c.next_packet_);
    if (slot.state == SentPacket::State::Flying) lost(c, slot);
    packet_.size = u32(w_.size() + wire::kIpOverhead);
    packet_.bulk = u32(packet_bulk_);
    packet_.sent_at = clock_;
    packet_.units = u16(c.sent_.units_end() - packet_.first_unit);
    slot = packet_;
    c.next_packet_++;
    if (status != SendStatus::Sent) {
        slot.state = SentPacket::State::Lost;
        c.sent_.each_unit(slot, [&](const UnitRef& u) { c.queues_[u.queue].lost(u.sequence, slot.number); });
        blocked_ = true;
        return false;
    }
    if (slot.state == SentPacket::State::Flying) {
        if (c.in_flight_ <= 0) c.rate_.begin(clock_, slot.number);
        c.in_flight_ += slot.size;
        c.bulk_in_flight_ += slot.bulk;
        c.last_asking_at_ = clock_;
    }
    if (slot.acknowledged > 0) c.ack_due_ = 0;
    c.last_sent_at_ = clock_;
    c.meter_.bytes_out += slot.size;
    c.totals_.datagrams_out++;
    const double bulk = packet_live_ > 0 || packet_bulk_ == 0 ? packet_bulk_ : slot.size;
    c.rate_.spend_bulk(bulk);
    c.rate_.spend_live(slot.size - bulk);
    return true;
}

/// Makes sure that a packet is open and takes `size` more bytes.
bool Transport::make_room(Connection& c, size_t size) {
    while (true) {
        if (!packet_open_) begin_packet(c);
        if (w_.room() >= size) return true;
        if (!send_packet(c)) return false;
    }
}

void Transport::say_goodbye(Connection& c) {
    c.goodbyes_++;
    begin_empty_packet(c);
    w_.u8(kClose);
    w_.u8(c.code_);
    send_packet(c);
}

SendStatus Transport::to_socket(Bytes datagram, const Endpoint& to) {
    const SendStatus status = socket_->send(datagram, to);
    if (status == SendStatus::Down) {
        if (down_since_ < 0) down_since_ = clock_;
    } else if (status == SendStatus::Sent && down_since_ >= 0) {
        COOP_INFO("net: the network is back after %.1f s", clock_ - down_since_);
        down_since_ = -1;
        for (auto& c : connections_) {
            c->probes_ = 0;
            c->last_asking_at_ = -1e9;
        }
    }
    return status;
}

/// A socket can stay dead when the network comes back, with or without saying so. Without a connection
/// nothing is sent that could tell, so mere silence is a reason too.
void Transport::repair_socket() {
    if (COOP_MUT("socket_stays_dead")) return;
    if (down_since_ >= 0) {
        if (clock_ - down_since_ < 1 || clock_ < next_repair_) return;
        next_repair_ = clock_ + 1;
        if (socket_->reopen() && connections_.empty()) down_since_ = -1;
    } else if (clock_ - heard_at_ >= std::max(repair_after_, kRepairAfter)) {
        heard_at_ = clock_;
        repair_after_ = std::min(2 * std::max(repair_after_, kRepairAfter), kRepairAtLeast);
        if (!socket_->reopen()) down_since_ = clock_;
    }
}

}  // namespace coop::net
