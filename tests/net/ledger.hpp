// Keeps book of messages: numbers them when they are sent and checks, when they arrive, that every
// delivery keeps its promise. One Account per direction of one membership (from joining to leaving).
#pragma once

#include <string>
#include <vector>

#include "base/bytes.hpp"
#include "net/session.hpp"
#include "testing.hpp"

namespace coop::net {

struct SentAccount {
    u32 serial = 0;  // no two memberships have the same
    u32 next[4] = {};
};

struct ReceivedAccount {
    u32 serial = 0;  // of the sender, learned from the first message
    u32 count[4] = {};
    u32 next_ordered = 0;
    i64 last_sequenced = -1;
    std::vector<bool> seen[2];  // unreliable, reliable unordered

    /// Empty when everything is right.
    std::string take(Delivery delivery, Bytes message);
    /// Empty when all reliable messages of the other side are here.
    std::string complete(const SentAccount& sent) const;
};

inline constexpr size_t kLedgerHeader = 13;

/// The next message of `account`; `size` bytes, at least kLedgerHeader.
inline const std::vector<u8>& next_message(SentAccount& account, Delivery delivery, size_t size, std::vector<u8>& out) {
    out.clear();
    Writer w(out);
    const u32 index = account.next[size_t(delivery)]++;
    w.u32(account.serial);
    w.u8(u8(delivery));
    w.u32(index);
    w.u32(u32(size));
    while (out.size() < size) out.push_back(u8(account.serial * 13 + index * 31 + out.size() * 7 + (out.size() >> 8)));
    return out;
}

inline std::string ReceivedAccount::take(Delivery delivery, Bytes message) {
    Reader r(message);
    const u32 from = r.u32();
    const u8 kind = r.u8();
    const u32 index = r.u32(), size = r.u32();
    if (!r.ok() || kind != u8(delivery) || size != message.size()) return "a message with a wrong head";
    for (size_t i = kLedgerHeader; i < message.size(); i++)
        if (message[i] != u8(from * 13 + index * 31 + i * 7 + (i >> 8))) return "a damaged message";
    if (serial == 0) serial = from;
    if (serial != from) return testing::format("a message of membership %u in membership %u", from, serial);
    count[kind]++;
    switch (delivery) {
        case Delivery::ReliableOrdered:
            if (index != next_ordered) return testing::format("ordered message %u instead of %u", index, next_ordered);
            next_ordered++;
            break;
        case Delivery::Sequenced:
            if (i64(index) <= last_sequenced) return testing::format("sequenced message %u after %lld", index, (long long)last_sequenced);
            last_sequenced = index;
            break;
        default: {
            std::vector<bool>& list = seen[delivery == Delivery::ReliableUnordered];
            if (list.size() <= index) list.resize(index + 1);
            if (list[index]) return testing::format("message %u (delivery %d) came twice", index, int(kind));
            list[index] = true;
        }
    }
    return {};
}

inline std::string ReceivedAccount::complete(const SentAccount& sent) const {
    const u32 ordered = sent.next[size_t(Delivery::ReliableOrdered)], unordered = sent.next[size_t(Delivery::ReliableUnordered)];
    if (next_ordered != ordered) return testing::format("%u of %u ordered messages arrived", next_ordered, ordered);
    if (count[size_t(Delivery::ReliableUnordered)] != unordered)
        return testing::format("%u of %u unordered messages arrived", count[size_t(Delivery::ReliableUnordered)], unordered);
    return {};
}

}  // namespace coop::net
