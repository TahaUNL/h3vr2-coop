// What the versions of the mod that others still have send, 0.2.1 and 0.1.3: written down as they have sent it, from a game with the content of these tests.
#pragma once

#include <string_view>
#include <vector>

#include "net/wire.hpp"

namespace coop::old {

using Datagram = std::vector<u8>;

inline Datagram bytes_of(std::string_view hex) {
    const auto digit = [](char c) { return u8(c <= '9' ? c - '0' : c - 'a' + 10); };
    Datagram out;
    for (size_t i = 0; i + 1 < hex.size(); i += 2) out.push_back(u8(digit(hex[i]) << 4 | digit(hex[i + 1])));
    return out;
}

/// Of one old version. Its host is called Hanna and is alone in her game for four; Ada knocks.
struct Version {
    const char* name;
    Datagram question, answer, knock, refusal;
    u32 mark, token;  // of the question, of the knock
    u64 compat;
};
inline const Version kVersions[] = {
    {"0.2.1", bytes_of("484328d1b26d02015af6c6e0"),
     bytes_of("4843e512913802027856341299ce92fc65efa925fb28350105302e322e3101040173dfedc3ca7628530548616e6e61"),
     bytes_of("48433ed54ea10203c421a49199ce92fc65efa925fb28350105302e322e312f868657ca98f45f0500000000000000612041f1e3418f4003416461"),
     bytes_of("4843f055288c0204048d92260099ce92fc65efa925fb28350105302e322e310104"), 0xe0c6f65a, 0x91a421c4, 0x25a9ef65fc92ce99},
    {"0.1.3", bytes_of("4843d831bcd70201714ab152"),
     bytes_of("4843c897a4c00202c0c6eae1398e9c3cc430e5abfb28350105302e312e330104012246eb059618a0fd0548616e6e61"),
     bytes_of("4843856af1340203af79dc1d398e9c3cc430e5abfb28350105302e312e33a1415a39484d3b3f0500000000000000c87fd93d79648f4003416461"),
     bytes_of("4843fe7b0f3902048d23926100398e9c3cc430e5abfb28350105302e312e330104"), 0x52b14a71, 0x1ddc79af, 0xabe530c43c9c8e39},
};

inline constexpr size_t kMark = net::wire::kHeader + 1;  // of a question and its answer; in the others the token stands there

/// Another number in the place of the mark or the token.
inline Datagram with(Datagram d, u32 number) {
    for (size_t i = 0; i < 4; i++) d[kMark + i] = u8(number >> (8 * i));
    const u32 check = net::wire::check_of(Bytes(d).subspan(6));
    for (size_t i = 0; i < 4; i++) d[2 + i] = u8(check >> (8 * i));
    return d;
}

}  // namespace coop::old
