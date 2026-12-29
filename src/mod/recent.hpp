// The hosts in whose games this player has been, for getting in again with one press, as they stand in coop.cfg:
//
//   recent=100.64.1.2 Ada, 192.168.1.20:48000 Captain Meatball
//
// The last one stands first. "%", "," and "#" mean something in this line or in the file: in a name they are
// written as %25, %2C and %23. Behind a name with Chinese signs can stand whose shapes they have: "田中#japan".
#pragma once

#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "base/letters.hpp"
#include "net/endpoint.hpp"

namespace coop::mod {

struct RecentHost {
    net::Endpoint address;
    std::string name;  // the one that he had then. Empty: not known
    letters::Shapes shapes = letters::Shapes::Unsaid;
    letters::Name called() const { return {name, shapes}; }
    friend bool operator==(const RecentHost&, const RecentHost&) = default;
};

/// What makes no sense is left out.
std::vector<RecentHost> read_recent(std::string_view value);
std::string write_recent(std::span<const RecentHost> hosts);
/// He stands first from now on, and nowhere else. Six are kept.
void remember(std::vector<RecentHost>& hosts, RecentHost host);

}  // namespace coop::mod
