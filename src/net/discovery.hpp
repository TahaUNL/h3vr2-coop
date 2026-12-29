// Finding hosts. Asks the whole network with a broadcast, asks typed addresses directly, and, because
// some devices never see broadcasts, asks the addresses of the own network one by one as well. Runs as
// long as the object lives: make one when the list is opened, destroy it when it is closed.
#pragma once

#include <memory>
#include <span>
#include <string>
#include <vector>

#include "net/endpoint.hpp"
#include "net/handshake.hpp"
#include "net/socket.hpp"

namespace coop::net {

using handshake::RunThere;

struct FoundHost {
    Endpoint address;     // for Session::join
    std::string name;     // of the host's player
    std::string version;  // of his mod
    u32 game_build = 0;
    int players = 0, max_players = 0;
    bool compatible = false;  // he has the same compat number as we
    bool has_room = false;    // he lets people in, and a place is free
    double round_trip = 0;    // seconds
    RunThere run = RunThere::NotAsked;  // about SearchConfig::run
    letters::Shapes shapes = letters::Shapes::Unsaid;  // of the Chinese signs in the name

    letters::Name called() const { return {name, shapes}; }
};

struct SearchConfig {
    u64 compat = 0;
    u64 run = 0;  // everybody is asked whether he plays this run (Session::set_run). 0: nobody is
    std::vector<u16> ports = {kDefaultPort};  // where a host may listen; everybody is asked at each of them
    /// Asked directly, for addresses typed by hand and those outside of the own network.
    std::vector<Endpoint> also;
    /// From local_networks(); the first one is asked address by address: as a whole up to a /22, of a larger
    /// one only the own /24.
    std::vector<LocalNetwork> networks;
    bool one_by_one = true;
    double ask_every = 1;       // seconds between broadcasts, and between questions to `also`
    double sweep_seconds = 2;   // the time over which the single questions are spread; more for more than 400 …
    double sweep_every = 5;     // … and how often that is done; it rests at least as long as it has asked
    double forget_after = 3.5;  // seconds without an answer until a host leaves the list
};

class LanSearch {
public:
    /// The socket may have any port. Null without a socket.
    static std::unique_ptr<LanSearch> start(std::unique_ptr<DatagramSocket> socket, const SearchConfig& config);
    ~LanSearch();
    LanSearch(const LanSearch&) = delete;
    LanSearch& operator=(const LanSearch&) = delete;

    /// What local_networks() says now. For every second or so: the Wi-Fi can come, or be another one, while the
    /// list is open. A new network is asked at once; when nothing has changed nothing happens.
    void set_networks(std::vector<LocalNetwork> networks);
    /// Every frame. True when hosts() has changed (a new host, one that is gone, other numbers).
    bool update(double now);
    /// In the order in which they were found. A host that answers from several addresses is listed once.
    std::span<const FoundHost> hosts() const;

private:
    struct Impl;
    explicit LanSearch(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

}  // namespace coop::net
