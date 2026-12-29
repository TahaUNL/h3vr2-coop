// IPv4 address and port.
#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "base/types.hpp"

namespace coop::net {

/// A host listens here unless told otherwise.
inline constexpr u16 kDefaultPort = 47777;

/// The address a.b.c.d as a number, a in the highest byte.
constexpr u32 ipv4(u32 a, u32 b, u32 c, u32 d) { return a << 24 | b << 16 | c << 8 | d; }

inline constexpr u32 kAnyAddress = 0;
inline constexpr u32 kLoopback = ipv4(127, 0, 0, 1);
inline constexpr u32 kBroadcast = 0xFFFFFFFF;

struct Endpoint {
    u32 address = 0;
    u16 port = 0;
    friend bool operator==(const Endpoint&, const Endpoint&) = default;
};

/// True for an address and port of one machine (not "any", broadcast or multicast).
constexpr bool is_single_machine(const Endpoint& e) { return e.address != 0 && (e.address >> 28) < 0xE && e.port != 0; }

/// Reads "192.168.1.20" or "192.168.1.20:5000"; blanks around it do not matter.
std::optional<Endpoint> parse_endpoint(std::string_view text, u16 default_port = kDefaultPort);

std::string address_text(u32 address);
std::string to_text(const Endpoint& endpoint);
/// As people type it: without the usual port.
std::string typed_text(const Endpoint& endpoint);

}  // namespace coop::net
