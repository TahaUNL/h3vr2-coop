// The only file of the network layer that talks to the system: BSD sockets on Android, Winsock on
// Windows.
#include <algorithm>
#include <bit>

#include "net/socket.hpp"

#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <mswsock.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace coop::net {

namespace {

#if defined(_WIN32)
using Handle = SOCKET;
int last_error() { return WSAGetLastError(); }
bool is_busy(int e) { return e == WSAEWOULDBLOCK || e == WSAENOBUFS; }
/// Errors that report the fate of an earlier datagram, or drop a single one: the next may be fine.
bool is_about_one_datagram(int e) {
    return e == WSAECONNRESET || e == WSAENETRESET || e == WSAEMSGSIZE || e == WSAEHOSTUNREACH || e == WSAENETUNREACH;
}
#else
using Handle = int;
int last_error() { return errno; }
bool is_busy(int e) { return e == EAGAIN || e == EWOULDBLOCK || e == ENOBUFS || e == ENOMEM || e == EINTR; }
bool is_about_one_datagram(int e) {
    return e == EINTR || e == ECONNREFUSED || e == ECONNRESET || e == EMSGSIZE || e == EHOSTUNREACH || e == ENETUNREACH;
}
#endif

sockaddr_in to_system(const Endpoint& e) {
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(e.port);
    a.sin_addr.s_addr = htonl(e.address);
    return a;
}

Endpoint from_system(const sockaddr_in& a) { return {ntohl(a.sin_addr.s_addr), ntohs(a.sin_port)}; }

void set_option(Handle s, int option, int value) {
    setsockopt(s, SOL_SOCKET, option, reinterpret_cast<const char*>(&value), sizeof value);
}

}  // namespace

std::unique_ptr<UdpSocket> UdpSocket::open(u16 port, u32 address, int* error) {
#if defined(_WIN32)
    WSADATA data;
    if (const int e = WSAStartup(MAKEWORD(2, 2), &data); e != 0) {
        if (error) *error = e;
        return nullptr;
    }
#endif
    std::unique_ptr<UdpSocket> socket(new UdpSocket(address, port));
    if (!socket->bind(port, error)) return nullptr;
    return socket;
}

UdpSocket::~UdpSocket() {
    close();
#if defined(_WIN32)
    WSACleanup();
#endif
}

void UdpSocket::close() {
    if (handle_ == kClosed) return;
#if defined(_WIN32)
    closesocket(Handle(handle_));
#else
    ::close(Handle(handle_));
#endif
    handle_ = kClosed;
}

bool UdpSocket::bind(u16 port, int* error) {
#if defined(_WIN32)
    const Handle s = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    const bool made = s != INVALID_SOCKET;
#else
    const Handle s = ::socket(AF_INET, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, IPPROTO_UDP);
    const bool made = s >= 0;
#endif
    if (!made) {
        if (error) *error = last_error();
        return false;
    }
    handle_ = std::intptr_t(s);
#if defined(_WIN32)
    u_long nonblocking = 1;
    ioctlsocket(s, FIONBIO, &nonblocking);
    // Without this, a peer that is gone makes the next receive fail.
    BOOL report = FALSE;
    DWORD returned = 0;
    WSAIoctl(s, SIO_UDP_CONNRESET, &report, sizeof report, nullptr, 0, &returned, nullptr, nullptr);
#endif
    set_option(s, SO_BROADCAST, 1);
    set_option(s, SO_RCVBUF, 1024 * 1024);  // wishes; the system may give less
    set_option(s, SO_SNDBUF, 512 * 1024);

    sockaddr_in address = to_system({local_.address, port});
    socklen_t length = sizeof address;
    if (::bind(s, reinterpret_cast<const sockaddr*>(&address), sizeof address) != 0 ||
        ::getsockname(s, reinterpret_cast<sockaddr*>(&address), &length) != 0) {
        if (error) *error = last_error();
        close();
        return false;
    }
    local_ = from_system(address);
    return true;
}

bool UdpSocket::reopen() {
    close();
    return bind(local_.port, nullptr) || (any_port_ && bind(0, nullptr));
}

bool UdpSocket::receive(std::span<u8> into, size_t& length, Endpoint& from) {
    for (int attempt = 0; attempt < 16 && handle_ != kClosed; attempt++) {
        sockaddr_in address{};
        socklen_t address_length = sizeof address;
        const auto n = ::recvfrom(Handle(handle_), reinterpret_cast<char*>(into.data()), int(into.size()), 0,
                                  reinterpret_cast<sockaddr*>(&address), &address_length);
        if (n >= 0) {
            length = size_t(n);
            from = from_system(address);
            return true;
        }
        if (!is_about_one_datagram(last_error())) return false;
    }
    return false;
}

SendStatus UdpSocket::send(Bytes datagram, const Endpoint& to) {
    if (handle_ == kClosed) return SendStatus::Down;
    const sockaddr_in address = to_system(to);
    const auto n = ::sendto(Handle(handle_), reinterpret_cast<const char*>(datagram.data()), int(datagram.size()), 0,
                            reinterpret_cast<const sockaddr*>(&address), sizeof address);
    if (n >= 0) return SendStatus::Sent;
    return is_busy(last_error()) ? SendStatus::Busy : SendStatus::Down;
}

// ---- local networks

namespace {

struct Ranked {
    int rank;
    LocalNetwork network;
};

int rank_of(bool wifi, u32 address) {
    const bool home = (address >> 24) == 10 || (address >> 20) == (ipv4(172, 16, 0, 0) >> 20) || (address >> 16) == (ipv4(192, 168, 0, 0) >> 16);
    return wifi ? 0 : home ? 1 : 2;
}

bool is_link_local(u32 address) { return (address >> 16) == (ipv4(169, 254, 0, 0) >> 16); }

std::vector<LocalNetwork> sorted(std::vector<Ranked>& found) {
    std::stable_sort(found.begin(), found.end(), [](const Ranked& a, const Ranked& b) { return a.rank < b.rank; });
    std::vector<LocalNetwork> out;
    for (Ranked& r : found) out.push_back(std::move(r.network));
    return out;
}

}  // namespace

#if defined(_WIN32)

std::vector<LocalNetwork> local_networks() {
    ULONG size = 16 * 1024;
    std::vector<u8> memory;
    ULONG result = ERROR_BUFFER_OVERFLOW;
    for (int attempt = 0; attempt < 3 && result == ERROR_BUFFER_OVERFLOW; attempt++) {
        memory.resize(size);
        result = GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER, nullptr,
                                      reinterpret_cast<IP_ADAPTER_ADDRESSES*>(memory.data()), &size);
    }
    if (result != NO_ERROR) return {};
    std::vector<Ranked> found;
    for (auto* a = reinterpret_cast<const IP_ADAPTER_ADDRESSES*>(memory.data()); a; a = a->Next) {
        if (a->OperStatus != IfOperStatusUp || a->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
        for (auto* u = a->FirstUnicastAddress; u; u = u->Next) {
            const u32 address = from_system(*reinterpret_cast<const sockaddr_in*>(u->Address.lpSockaddr)).address;
            if (is_link_local(address)) continue;
            found.push_back({rank_of(a->IfType == IF_TYPE_IEEE80211, address), {address, u->OnLinkPrefixLength, a->AdapterName}});
        }
    }
    return sorted(found);
}

#else

std::vector<LocalNetwork> local_networks() {
    ifaddrs* list = nullptr;
    if (getifaddrs(&list) != 0) return {};
    std::vector<Ranked> found;
    for (const ifaddrs* i = list; i; i = i->ifa_next) {
        if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET || !(i->ifa_flags & IFF_UP) || (i->ifa_flags & IFF_LOOPBACK)) continue;
        const u32 address = from_system(*reinterpret_cast<const sockaddr_in*>(i->ifa_addr)).address;
        if (is_link_local(address)) continue;
        const std::string name = i->ifa_name ? i->ifa_name : "";
        int prefix = 24;
        if (i->ifa_netmask) prefix = std::popcount(from_system(*reinterpret_cast<const sockaddr_in*>(i->ifa_netmask)).address);
        found.push_back({rank_of(name.starts_with("wlan"), address), {address, prefix, name}});
    }
    freeifaddrs(list);
    return sorted(found);
}

#endif

}  // namespace coop::net
