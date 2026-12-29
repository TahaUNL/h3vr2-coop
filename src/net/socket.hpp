// Sockets for datagrams, and the addresses of this machine.
#pragma once

#include <memory>
#include <span>
#include <string>
#include <vector>

#include "net/endpoint.hpp"

namespace coop::net {

enum class SendStatus : u8 {
    Sent,
    Busy,  // the system's buffer is full: try again in the next frame
    Down,  // there is no network right now, or the socket is dead
};

/// A socket that never blocks. The network layer owns it and is the only one that uses it.
class DatagramSocket {
public:
    virtual ~DatagramSocket() = default;
    virtual Endpoint local() const = 0;
    /// Takes one datagram that has arrived. False: there is none.
    virtual bool receive(std::span<u8> into, size_t& length, Endpoint& from) = 0;
    virtual SendStatus send(Bytes datagram, const Endpoint& to) = 0;
    /// Opens the socket anew on the same port (or on any port, if it was not asked for a certain one
    /// and the old one is taken). Datagrams that were waiting are lost. False: not possible now.
    virtual bool reopen() = 0;
};

/// IPv4 UDP on Android and Windows.
class UdpSocket final : public DatagramSocket {
public:
    /// Port 0 takes any free port. Null when the port is taken or there is no permission; `error`
    /// then has the system's number.
    static std::unique_ptr<UdpSocket> open(u16 port, u32 address = kAnyAddress, int* error = nullptr);
    ~UdpSocket() override;

    Endpoint local() const override { return local_; }
    bool receive(std::span<u8> into, size_t& length, Endpoint& from) override;
    SendStatus send(Bytes datagram, const Endpoint& to) override;
    bool reopen() override;

private:
    UdpSocket(u32 address, u16 wanted_port) : local_{address, wanted_port}, any_port_(wanted_port == 0) {}
    bool bind(u16 port, int* error);
    void close();

    static constexpr std::intptr_t kClosed = -1;
    std::intptr_t handle_ = kClosed;
    Endpoint local_;
    bool any_port_;
};

struct LocalNetwork {
    u32 address = 0;  // this machine's
    int prefix = 24;  // bits of the network part
    std::string name;
};

/// The IPv4 networks this machine is in. First the one other players most likely use: Wi-Fi, then
/// private addresses, then the rest.
std::vector<LocalNetwork> local_networks();

}  // namespace coop::net
