#include "net/endpoint.hpp"

#include <charconv>
#include <cstdio>

namespace coop::net {

namespace {

/// Takes a number from the front of `text`.
bool take_number(std::string_view& text, u32 max, u32& out) {
    const char* end = text.data() + text.size();
    const auto [after, error] = std::from_chars(text.data(), end, out);
    if (error != std::errc() || out > max) return false;
    text.remove_prefix(size_t(after - text.data()));
    return true;
}

bool take(std::string_view& text, char wanted) {
    if (text.empty() || text.front() != wanted) return false;
    text.remove_prefix(1);
    return true;
}

}  // namespace

std::optional<Endpoint> parse_endpoint(std::string_view text, u16 default_port) {
    constexpr std::string_view kBlank = " \t\r\n";
    const size_t first = text.find_first_not_of(kBlank);
    if (first == std::string_view::npos) return std::nullopt;
    text = text.substr(first, text.find_last_not_of(kBlank) - first + 1);

    u32 part[4], port = default_port;
    for (int i = 0; i < 4; i++) {
        if (i > 0 && !take(text, '.')) return std::nullopt;
        if (!take_number(text, 255, part[i])) return std::nullopt;
    }
    if (take(text, ':') && !take_number(text, 65535, port)) return std::nullopt;
    if (!text.empty()) return std::nullopt;
    return Endpoint{ipv4(part[0], part[1], part[2], part[3]), u16(port)};
}

std::string address_text(u32 a) {
    char buffer[20];
    std::snprintf(buffer, sizeof buffer, "%u.%u.%u.%u", a >> 24, (a >> 16) & 255, (a >> 8) & 255, a & 255);
    return buffer;
}

std::string to_text(const Endpoint& e) { return address_text(e.address) + ":" + std::to_string(e.port); }
std::string typed_text(const Endpoint& e) { return e.port == kDefaultPort ? address_text(e.address) : to_text(e); }

}  // namespace coop::net
