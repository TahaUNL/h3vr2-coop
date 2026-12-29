// The same machines with the mod's own session control over a simulated network: real answers to a wish to join, real
// silences and timeouts, a way back that is tried for a minute, two seconds to put things down before one leaves.
#pragma once

#include "mod/session_control.hpp"
#include "net/sim_network.hpp"
#include "party.hpp"
#include "rep/session_link.hpp"

namespace made_up {

class RealParty final : public Party {
public:
    RealParty(int machines, u64 seed) : Party(machines, seed), sim_(seed) {
        sim_.now = net.now;
        for (auto& m : all) {
            seats_.push_back(std::make_unique<Seat>(*this, *m, seed));
            m->game.hears_about = [&seat = *seats_.back()](rep::PeerId p) {
                for (const net::Peer& peer : seat.control.players())
                    if (peer.id == p) return Bytes(peer.about);
                return Bytes();
            };
        }
    }

    void open_session() override { seat(0).control.host(); }
    void join(int i) override {
        if (seat(i).control.state() == State::Idle) seat(i).control.join(net::address_text(seat(0).address));
    }
    void leave(int i) override { seat(i).control.leave(); }
    void set_line(int i, double latency, double jitter, double loss) override {
        sim_.set_quality(seat(i).address, {.min_latency = latency, .max_latency = latency + jitter, .loss = loss});
    }
    void outage(int i, double seconds) override {
        sim_.cut(seat(i).address, true, true);
        seat(i).cut_until = std::max(seat(i).cut_until, net.now + seconds);
    }
    /// Longer than the host waits: then he gets back in as soon as the network is there. Or longer than he himself does.
    void lose(int i, double, bool again) override { outage(i, again ? 70 : 310); }
    void give_up(int i) override { seat(i).control.stop_waiting(); }
    void change_roles(int i) override {
        Party::change_roles(i);
        std::swap(seats_[0], seats_[size_t(i)]);
    }
    void put_to_sleep(int i, double) override { (*this)[i].asleep = true; }

    mod::session::State state(int i) { return seat(i).control.state(); }

private:
    using State = mod::session::State;

    struct Seat final : mod::SessionPort {
        Seat(RealParty& party, Machine& m, u64 seed)
            : party(party), m(m), address(net::ipv4(10, 0, 0, u8(m.number + 1))), dice(mix64(seed * 4 + u64(m.number))), control(*this) {}

        std::unique_ptr<net::DatagramSocket> open_socket(u16 port) override { return party.sim_.open_at({address, port ? port : party.next_port_++}); }
        std::vector<net::LocalNetwork> networks() override { return {}; }
        net::Identity identity() override {
            net::Identity me;
            me.name = "machine " + std::to_string(Game::people[size_t(m.number)]);
            me.install_id = u64(100 + Game::people[size_t(m.number)]);
            me.about = about();
            return me;
        }
        std::vector<u8> about() override { return m.off ? std::vector<u8>() : m.core.about(); }
        u16 port() override { return net::kDefaultPort; }
        std::string why_not() override {
            if (m.core.goes_on() && m.game.loading()) return "";
            const char* why = scene::why_no_session(m.game.kind(), m.game.loading(), true);
            return why ? why : "";
        }
        void before_first_game() override {}
        void asked_for(const net::Endpoint&) override {}
        void played_with(const net::Endpoint&, const letters::Name&) override {}
        std::unique_ptr<mod::SessionUser> game_started(net::Session& session, mod::app::Role role) override {
            auto user = std::make_unique<User>(m, session);
            m.worlds = 0;
            m.sessions++;
            m.session = party.host().sessions;
            m.game.left_because.clear();
            m.game.registry = m.registry.get();
            m.game.coming_back = false;
            m.core.session_started(role == mod::app::Role::Host, *m.registry);
            put_down = dice.below(80);
            return user;
        }
        void game_ended() override {
            m.game.coming_back = control.state() == State::Reconnecting;
            m.core.session_ended();
            m.game.registry = nullptr;
            party.has_left(m);
        }
        bool ready_to_leave() override { return --put_down < 0; }
        void tell(const std::string& text) override { Story::note("session: " + text); }

        RealParty& party;
        Machine& m;
        const u32 address;
        net::Random dice;
        double cut_until = 0;
        int put_down = 0;  // frames that it takes
        mod::SessionControl control;
    };

    struct User final : mod::SessionUser {
        User(Machine& m, net::Session& session) : m(m), link(session) { m.registry = rep::Replicator::create(link, m, kKinds); }
        ~User() override { m.registry.reset(); }
        void receive(double now) override { m.registry->receive(now); }
        void flush(double now) override { m.registry->flush(now); }
        net::SessionListener& listener() override { return link; }

        Machine& m;
        rep::SessionLink link;
    };

    Seat& seat(int i) { return *seats_[size_t(i)]; }

    void time_goes_on() override {
        sim_.now = net.now;
        for (auto& s : seats_)
            if (s->cut_until > 0 && net.now >= s->cut_until) {
                s->cut_until = 0;
                sim_.cut(s->address, false, false);
            }
    }
    void receive(Machine& m, double now) override {
        if (seats_.empty()) return;  // the base class runs before there is a network
        seat(m.number).control.receive(now);
        m.game.coming_back = state(m.number) == State::Reconnecting;
    }
    void flush(Machine& m, double now) override {
        if (!seats_.empty()) seat(m.number).control.flush(now);
    }
    void say_about(Machine&) override {}
    void words_arrive() override {}
    void wants_to_leave(Machine& m) override {
        m.left_because.push_back(std::exchange(m.game.left_because, {}));
        const std::string& why = m.left_because.back();
        m.stopped |= m.number != 0 && m.game.left_how == mod::session::Leave::Own;
        seat(m.number).control.leave(m.game.stays_to_be_read.contains(why) ? why : "", m.game.left_how);
    }
    void open_the_session_of(Machine& m) override { seat(m.number).control.host(); }
    /// The app ends without a word: nothing of it gets out any more.
    void cut_off(int i) override {
        Seat& s = seat(i);
        sim_.cut(s.address, true, true);
        std::destroy_at(&s.control);
        std::construct_at(&s.control, s);
        sim_.cut(s.address, s.cut_until > 0, s.cut_until > 0);
    }

    net::SimNetwork sim_;
    u16 next_port_ = 40000;
    std::vector<std::unique_ptr<Seat>> seats_;
};

}  // namespace made_up
