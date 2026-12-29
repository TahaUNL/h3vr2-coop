// The outside of every datagram. This part and the messages in handshake.hpp must never change, so
// that two different versions of the mod can still tell each other why they do not fit.
//
//   u16 magic | u32 check | u8 kind | body
//
// `check` covers everything after it. A datagram that is damaged or not ours is dropped.
#pragma once

#include <optional>
#include <span>

#include "base/bytes.hpp"
#include "base/hash.hpp"
#include "base/mutation.hpp"

namespace coop::net::wire {

/// Fits through every usual path without being split, tunnels included.
inline constexpr size_t kMaxDatagram = 1200;
/// What IPv4 and UDP add to a datagram.
inline constexpr size_t kIpOverhead = 28;
inline constexpr size_t kHeader = 7;
inline constexpr u16 kMagic = 0x4348;

enum class Kind : u8 {
    Connected = 1,  // u32 token | u16 packet number | chunks (transport.cpp)
    Message = 2,    // a message outside of any connection (handshake.hpp)
    Closed = 3,     // u32 token | u8 code: "this connection is over", 0: "I do not know it"
};

inline u32 check_of(Bytes covered) { return u32(hash64(covered, kMagic)); }

/// Leaves room for the header; the body is written after it, then seal() is called.
inline Writer begin(std::span<u8> memory, Kind kind) {
    Writer w(memory);
    w.u16(kMagic);
    w.u32(0);
    w.u8(u8(kind));
    return w;
}

/// Fills in the check of a finished datagram that lies in `memory`.
inline Bytes seal(std::span<u8> memory, const Writer& w) {
    const u32 check = check_of(w.bytes().subspan(6));
    for (int i = 0; i < 4; i++) memory[size_t(2 + i)] = u8(check >> (8 * i));
    return w.bytes();
}

/// Kind of a datagram, whose body starts at kHeader. Nothing if it is not ours or damaged.
inline std::optional<Kind> open(Bytes datagram) {
    if (datagram.size() < kHeader || datagram.size() > kMaxDatagram) return std::nullopt;
    Reader r(datagram);
    const u16 magic = r.u16();
    const u32 check = r.u32();
    const u8 kind = r.u8();
    if (magic != kMagic || kind < 1 || kind > 3) return std::nullopt;
    if (check != check_of(datagram.subspan(6)) && !COOP_MUT("damage_not_noticed")) return std::nullopt;
    return Kind(kind);
}

}  // namespace coop::net::wire
