// One start of the game with the whole mod in it, two features that write down what they are told, and a friend
// on another machine.
#pragma once

#include <algorithm>
#include <array>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include "fakes.hpp"
#include "helpers.hpp"
#include "mod/files.hpp"
#include "mod/mod.hpp"
#include "mod/settings.hpp"
#include "mod/version.hpp"
#include "net/handshake.hpp"
#include "net/sim_network.hpp"
#include "net/wire.hpp"

namespace coop::mod {

struct FakeGame final : Game, net::SessionListener {
    net::Session& session;
    rep::Listener& features;
    FakeRegistry fake;
    const bool* broken = nullptr;
    FakeGame(net::Session& s, rep::Listener& l) : session(s), features(l) { fake.me = s.local_id(); }
    void receive(double now) override {
        if (*broken) throw std::runtime_error("cannot read");
        session.receive(now);
    }
    void flush(double now) override { session.flush(now); }
    void on_peer_joined(const net::Peer& p) override { fake.others.insert(p.id); }
    void on_peer_left(const net::Peer& p, net::LeaveReason) override {
        fake.others.erase(p.id);
        features.peer_left(p.id);
    }
    net::SessionListener& listener() override { return *this; }
    rep::Replicator& registry() override { return fake; }
};

struct Content : Recorder {
    Content() : Recorder("content") {}
};
struct Items : Recorder {
    bool crashes = false;
    Items() : Recorder("items", {3}) {}
    void update(const Frame& f) override {
        if (crashes) *static_cast<volatile int*>(nullptr) = 1;
        Recorder::update(f);
    }
    std::vector<rep::KindRules> rules() const override { return {{.kind = 3, .name = "item", .claimable = true}}; }
};

struct Run {
    TestClock clock;
    TestFolder folder;
    net::SimNetwork net{1};
    std::unique_ptr<Mod> mod;
    Items* items = nullptr;
    std::vector<rep::KindRules> rules;
    net::Session* running = nullptr;  // of the last game that was started here
    std::string excuse, doing;
    net::PeerId watches = net::kNoPeer;
    std::vector<bool> own_body;          // what the features were told
    std::vector<run::Rules> own_rules;
    run::Rules hosts_rules;              // what they answer
    u64 content = 5, player = 0;
    bool own_run = false;
    bool in_a_machine = false;
    bool plays_the_noted_run = false;
    std::vector<u8> about;                          // what "scene" says about my player
    int profile = 0;
    std::vector<std::vector<u8>> set_out;           // what the feature was asked to go on with
    std::string stays_because;                      // … and its answer
    Headset headset;                                // what it answers when it is asked how busy it is
    const char* place = nullptr;
    int enemies = -1;
    bool (*disk)() = nullptr;                       // of the log file
    bool black = false, throws_when_receiving = false, throws_when_looking = false, begun = false;
    static inline std::vector<std::string> android;

    struct Friend final : net::SessionListener {
        std::unique_ptr<net::Session> session;
        std::vector<u8> about;
    } other;

    explicit Run(const std::string& name) : folder(name) {
        write_all(folder / "SaveData/Profile0/Economy.json.gz", "money");
        write_all(folder / "inside/x", "");
    }
    Run(const std::string& path, TestFolder::AsItIs as_it_is) : folder(path, as_it_is) {}
    ~Run() { mod.reset(); }

    Outside outside() {
        Outside o;
        o.open_socket = [this](u16 port) {
            static u16 next = 30000;
            return net.open_at({net::ipv4(10, 0, 0, 1), port ? port : ++next});
        };
        o.networks = [] { return std::vector<net::LocalNetwork>{{net::ipv4(10, 0, 0, 1), 24, "wlan0"}}; };
        o.make_game = [this](net::Session& s, rep::Listener& l, std::span<const rep::KindRules> r) {
            rules.assign(r.begin(), r.end());
            running = &s;
            auto game = std::make_unique<FakeGame>(s, l);
            game->broken = &throws_when_receiving;
            return game;
        };
        o.log = [](log::Level, const char* line) { android.push_back(line); };
        o.log_file.disk = disk;
        o.content = [this] { return content; };
        o.why_not = [this] { return excuse.empty() ? nullptr : excuse.c_str(); };
        o.black = [this] { return black; };
        o.doing = [this] { return std::string_view(doing); };
        o.watching = [this](net::PeerId p) { return p == watches; };
        o.own_run = [this] { return own_run; };
        o.in_a_machine = [this] { return in_a_machine; };
        o.plays_the_noted_run = [this] { return plays_the_noted_run; };
        o.about = [this] { return about; };
        o.own_body = [this](bool on) { own_body.push_back(on); };
        o.own_rules = [this](const run::Rules& rules) { own_rules.push_back(rules); };
        o.rules = [this] { return hosts_rules; };
        o.profile = [this] { return profile; };
        o.headset = headset;
        o.place = [this] { return place; };
        o.enemies = [this] { return enemies; };
        o.set_out = [this](Bytes world) {
            set_out.emplace_back(world.begin(), world.end());
            return stays_because;
        };
        o.player = [this] {
            if (throws_when_looking) throw std::runtime_error("no player");
            return player;
        };
        return o;
    }
    /// Lines of the log with this in them, without their time.
    static std::vector<std::string> lines(std::string_view part) {
        std::vector<std::string> all;
        std::copy_if(android.begin(), android.end(), std::back_inserter(all), [&](const std::string& s) { return s.find(part) != s.npos; });
        return all;
    }
    /// Of a run with others that is over nothing is left but what the feature keeps about its player.
    void write_kept(u8 in_profile) {
        Kept kept;
        kept[in_profile] = {1, 2, 3};
        const std::vector<u8> bytes = encode({}, kept);
        write_all(folder / "inside/coop-runs.bin", std::string(bytes.begin(), bytes.end()));
    }
    /// A note about a run with others, in this profile of the game.
    void write_note(bool hosted, u8 in_profile = 0) {
        Note n;
        n.run = 77;
        n.profile = in_profile;
        n.hosted = hosted;
        n.names = {"Hanna"};
        n.addresses = {{net::ipv4(10, 0, 0, 2), net::kDefaultPort}};
        n.world = {1};
        const std::vector<u8> bytes = encode({n});
        write_all(folder / "inside/coop-runs.bin", std::string(bytes.begin(), bytes.end()));
    }
    void start(const std::string& build = "build 1") {
        mod.reset();
        android.clear();
        Recorder::told.clear();
        own_body.clear();
        own_rules.clear();
        mod = std::make_unique<Mod>(outside());
        begun = mod->begin({folder / "mod", folder / "inside", folder / "SaveData"}, {build, "game 1"});
        if (!begun) return;
        mod->set_game_version("20261115D");
        mod->modules().add<Content>();
        items = &mod->modules().add<Items>();
        mod->install();
    }
    void frame(double dt = 0.0139) {
        TestClock::now += dt;
        net.now += dt;
        mod->frame_start();
        mod->frame_end();
        if (other.session) {
            other.session->receive(net.now);
            other.session->flush(net.now);
        }
    }
    void run(double seconds) {
        for (const double end = net.now + seconds; net.now < end;) frame();
    }
    session::State state() const { return mod->session()->state(); }
    void friend_joins() {
        net::SessionConfig c;
        c.me.name = "Ayse";
        c.me.compat = compat(5);
        c.me.install_id = 77;
        c.me.about = other.about;
        other.session = net::Session::join(net.open_at({net::ipv4(10, 0, 0, 2), 40000}), {net::ipv4(10, 0, 0, 1), net::kDefaultPort}, c, other);
    }
    /// The number by which a host would recognise this headset: from its knock at one who does not answer.
    u64 number_in_a_knock() {
        auto socket = net.open_at({net::ipv4(10, 0, 0, 99), net::kDefaultPort});
        session::join("10.0.0.99");
        run(1);
        session::leave();
        run(0.1);
        std::array<u8, 1500> memory;
        size_t length = 0;
        net::Endpoint from;
        net::handshake::Knock knock;
        while (socket->receive(memory, length, from)) {
            const Bytes datagram = Bytes(memory).first(length);
            if (net::wire::open(datagram) == net::wire::Kind::Message && net::handshake::read(datagram.subspan(net::wire::kHeader), knock)) return knock.install_id;
        }
        return 0;
    }
    std::string log_text() {
        std::string all;
        for (const files::Numbered& n : files::numbered(folder / "mod/coop-logs")) all += read_all(folder / "mod/coop-logs/" + n.name);
        return all;
    }
    static bool said(std::string_view part) { return times(part) > 0; }
    static int times(std::string_view part) {
        return int(std::count_if(android.begin(), android.end(), [&](const std::string& s) { return s.find(part) != s.npos; }));
    }
};

}  // namespace coop::mod
