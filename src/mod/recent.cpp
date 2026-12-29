#include "mod/recent.hpp"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <optional>
#include <utility>

#include "base/mutation.hpp"
#include "net/names.hpp"

namespace coop::mod {

namespace {

constexpr size_t kMost = 6;
constexpr std::string_view kBlanks = " \t";

std::string escaped(std::string_view name) {
    std::string out;
    for (const char c : name) {
        if ((c != '%' && c != ',' && c != '#') || COOP_MUT("names_break_the_list")) {
            out += c;
            continue;
        }
        char code[4];
        std::snprintf(code, sizeof code, "%%%02X", unsigned(c));
        out += code;
    }
    return out;
}

/// A "%" that begins nothing stands for itself.
std::string unescaped(std::string_view text) {
    std::string out;
    while (!text.empty()) {
        u8 code = 0;
        if (text.size() >= 3 && text[0] == '%' && std::from_chars(&text[1], &text[1] + 2, code, 16).ptr == &text[1] + 2) {
            out += char(code);
            text.remove_prefix(3);
        } else {
            out += text[0];
            text.remove_prefix(1);
        }
    }
    return out;
}

std::optional<RecentHost> read_one(std::string_view entry) {
    const size_t begin = std::min(entry.find_first_not_of(kBlanks), entry.size());
    const size_t end = std::min(entry.find_first_of(kBlanks, begin), entry.size());
    const auto address = net::parse_endpoint(entry.substr(begin, end - begin));
    if (!address || !net::is_single_machine(*address)) return std::nullopt;
    std::string_view name = entry.substr(end);
    const size_t mark = name.rfind('#');
    const letters::Shapes shapes = mark == name.npos ? letters::Shapes::Unsaid : letters::shapes_from(name.substr(mark + 1));
    if (shapes != letters::Shapes::Unsaid) name = name.substr(0, mark);
    return RecentHost{*address, net::clean_name(unescaped(name), ""), shapes};
}

}  // namespace

std::vector<RecentHost> read_recent(std::string_view value) {
    std::vector<RecentHost> hosts;
    while (!value.empty() && hosts.size() < kMost) {
        const size_t comma = std::min(value.find(','), value.size());
        std::optional<RecentHost> host = read_one(value.substr(0, comma));
        value.remove_prefix(std::min(comma + 1, value.size()));
        const auto same = [&](const RecentHost& h) { return h.address == host->address; };
        if (host && std::none_of(hosts.begin(), hosts.end(), same)) hosts.push_back(std::move(*host));
    }
    return hosts;
}

std::string write_recent(std::span<const RecentHost> hosts) {
    std::string value;
    for (const RecentHost& h : hosts) {
        value += (value.empty() ? "" : ", ") + net::typed_text(h.address);
        if (h.name.empty()) continue;
        value += " " + escaped(h.name);
        if (h.shapes != letters::Shapes::Unsaid && !COOP_MUT("a_host_loses_his_shapes")) value += "#" + std::string(letters::word_for(h.shapes));
    }
    return value;
}

void remember(std::vector<RecentHost>& hosts, RecentHost host) {
    if (!COOP_MUT("a_host_twice_in_the_list")) std::erase_if(hosts, [&](const RecentHost& h) { return h.address == host.address; });
    hosts.insert(hosts.begin(), std::move(host));
    if (hosts.size() > kMost) hosts.resize(kMost);
}

}  // namespace coop::mod
