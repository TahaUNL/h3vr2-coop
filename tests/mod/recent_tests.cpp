// The list of the hosts of before: one line in coop.cfg that survives every name and everything that somebody writes into it by hand.
#include "helpers.hpp"
#include "mod/recent.hpp"
#include "mod/settings.hpp"
#include "net/names.hpp"
#include "net/random.hpp"

using namespace coop;
using namespace coop::mod;

namespace {

net::Endpoint at(u32 last, u16 port = net::kDefaultPort) { return {net::ipv4(10, 0, 0, last), port}; }

/// Through the file, and read by the next start.
std::vector<RecentHost> through_the_file(const std::string& folder, const std::vector<RecentHost>& hosts) {
    std::filesystem::remove(folder + "/coop.cfg");
    Settings s;
    s.load(folder + "/coop.cfg");
    CHECK(s.set(key::kRecent, write_recent(hosts)));
    Settings again;
    again.load(folder + "/coop.cfg");
    return read_recent(again.text(key::kRecent));
}

}  // namespace

TEST(Recent_TheNewestFirstAndEachOnce) {
    std::vector<RecentHost> hosts;
    for (u32 i = 1; i <= 8; i++) remember(hosts, {at(i), "Nr. " + std::to_string(i)});
    REQUIRE(hosts.size() == 6);
    CHECK(hosts.front() == (RecentHost{at(8), "Nr. 8"}) && hosts.back() == (RecentHost{at(3), "Nr. 3"}));
    remember(hosts, {at(5), "Nora"});  // again, and he is called something else by now
    REQUIRE(hosts.size() == 6);
    CHECK(hosts[0] == (RecentHost{at(5), "Nora"}) && hosts[1].address == at(8) && hosts[4].address == at(4));
    remember(hosts, {at(5, 48000), "Nora"});  // another port is another game
    CHECK(hosts.size() == 6 && hosts[1].address == at(5) && hosts.back().address == at(4));
}

TEST(Recent_WhatStandsInTheFile) {
    CHECK_EQ(write_recent({}), std::string());
    const std::vector<RecentHost> hosts = {{{net::ipv4(100, 64, 1, 2), net::kDefaultPort}, "Nora"}, {at(20, 48000), "Captain Meatball, Jr. #1 100%"}, {at(3), ""}};
    CHECK_EQ(write_recent(hosts), std::string("100.64.1.2 Nora, 10.0.0.20:48000 Captain Meatball%2C Jr. %231 100%25, 10.0.0.3"));
    CHECK(read_recent(write_recent(hosts)) == hosts);
}

/// Whose shapes a name has stands behind it, and never becomes a part of it.
TEST(Recent_InTheirShapes) {
    using letters::Shapes;
    TestFolder folder("recent-shapes");
    const std::vector<RecentHost> hosts = {{at(1), "田中直樹", Shapes::Japan}, {at(2), "直#japan", Shapes::HongKong}, {at(3), "直#japan"}, {at(4), "直"}, {at(5), "Nora", Shapes::Taiwan}};
    CHECK_EQ(write_recent(hosts), std::string("10.0.0.1 田中直樹#japan, 10.0.0.2 直%23japan#hongkong, 10.0.0.3 直%23japan, 10.0.0.4 直, 10.0.0.5 Nora#taiwan"));
    CHECK(through_the_file(folder.path, hosts) == hosts);
    // By hand, or of a later version: what is no word for one belongs to the name.
    CHECK((read_recent("10.0.0.1 直 #korea, 10.0.0.2 Tim#1, 10.0.0.3 直#mars, 10.0.0.4 #japan") ==
           std::vector<RecentHost>{{at(1), "直", Shapes::Korea}, {at(2), "Tim#1"}, {at(3), "直#mars"}, {at(4), "", Shapes::Japan}}));
}

/// Every name that a host can have comes back as it was, beside its address and beside the others.
TEST(Recent_SurvivesEveryName) {
    TestFolder folder("recent-names");
    net::Random random(5);
    const char* const letters[] = {"ğ", "Ж", "é", "א", "ع", "你", "😀", "\u200C", "\u0301"};
    const std::string signs = ",#%;= \t\"'\\/<>:.%2C%23%25";
    for (int round = 0; round < 60; round++) {
        std::vector<RecentHost> hosts;
        for (u32 i = 1; i <= 6; i++) {
            std::string name;
            for (int n = 1 + random.below(40); n > 0; n--) {
                const int kind = random.below(4);
                if (kind == 0) name += signs[size_t(random.below(int(signs.size())))];
                else if (kind == 1) name += char(random.below(256));
                else if (kind == 2) name += letters[random.below(int(std::size(letters)))];
                else name += char('a' + random.below(26));
            }
            hosts.push_back({at(i, random.chance(0.5) ? net::kDefaultPort : u16(1024 + random.below(60000))), net::clean_name(name)});
        }
        CHECK_MSG(through_the_file(folder.path, hosts) == hosts, "round %d: %s", round, write_recent(hosts).c_str());
    }
    for (const char* name : {"Tim #1", "a, b", "# no remark", "100%", "%41", "Işıl Çağrı Öztürk", "Łukasz #1", "محمد, علي", "王小明", "علی\u200Cرضا", "10.0.0.7", "<size=900>A"})
        CHECK_MSG(through_the_file(folder.path, {{at(1), name}, {at(2), "Bob"}}) == (std::vector<RecentHost>{{at(1), name}, {at(2), "Bob"}}), "%s", name);
}

/// Every character that a name can have, in the middle and at its ends; of the rare ones a part. What a name of my own is made of
/// comes back out of the file as well.
TEST(Recent_EveryCharacter) {
    const auto sign = [](u32 c) {
        std::string out;
        if (c < 0x80) return out += char(c);
        const int more = c < 0x800 ? 1 : c < 0x10000 ? 2 : 3;
        out += char((0xF0 << (3 - more) & 0xFF) | c >> (6 * more));
        for (int i = more - 1; i >= 0; i--) out += char(0x80 | (c >> (6 * i) & 0x3F));
        return out;
    };
#if defined(_DEBUG)
    constexpr u32 each = 10;
#else
    constexpr u32 each = 1;
#endif
    int names = 0;
    for (u32 c = 1; c < 0x30000; c += c < 0x100 ? 1 : c < 0x3000 ? each : 37 * each) {
        for (const std::string& raw : {"A" + sign(c) + "B", sign(c) + "B", "A" + sign(c), "A " + sign(c) + "B", sign(c)}) {
            const std::string name = net::clean_name(raw, "");
            if (name.empty()) continue;
            names++;
            const std::vector<RecentHost> hosts = {{at(1), name}, {at(2), "Bob"}};
            Settings s;  // without a file it keeps what it would read again
            s.set(key::kRecent, write_recent(hosts));
            CHECK_MSG(read_recent(s.text(key::kRecent)) == hosts, "U+%04X: %s", c, s.text(key::kRecent).c_str());
            s.set(key::kName, name);  // but for a remark, which he cannot type either
            if (name.find(" #") == name.npos) CHECK_MSG(net::clean_name(s.text(key::kName), "") == name, "U+%04X: %s", c, s.text(key::kName).c_str());
        }
    }
    CHECK_MSG(names > 60000 / int(each), "%d", names);
}

TEST(Recent_HandMadeNonsense) {
    const std::vector<RecentHost> nora = {{at(1), "Nora"}};
    for (const char* text : {"10.0.0.1 Nora", " 10.0.0.1:47777   Nora  ", ",, 10.0.0.1 Nora ,", "Nora, 10.0.0.1 Nora", "10.0.0.256 Bob, 10.0.0.1 Nora, 10.0.0.1 Bob", "0.0.0.0 A, 255.255.255.255 B, 10.0.0.1 Nora",
                             "10.0.0.1:0 X, 10.0.0.1\tNora", "10.0.0.1 No\x01ra"})
        CHECK_MSG(read_recent(text) == nora, "%s: %s", text, write_recent(read_recent(text)).c_str());
    for (const char* text : {"", "   ", ",", "Nora", "10.0.0", "10.0.0.1.2 Nora", "%", "#", "10.0.0.1:99999 Nora"}) CHECK_MSG(read_recent(text).empty(), "%s", text);
    CHECK(read_recent("10.0.0.1") == (std::vector<RecentHost>{{at(1), ""}}));
    CHECK(read_recent("10.0.0.1 50% %4 %zz") == (std::vector<RecentHost>{{at(1), "50% %4 %zz"}}));
    CHECK_EQ(read_recent("10.0.0.1 A,10.0.0.2 B,10.0.0.3 C,10.0.0.4 D,10.0.0.5 E,10.0.0.6 F,10.0.0.7 G").size(), size_t(6));
    net::Random random(9);
    for (int round = 0; round < 500; round++) {  // any bytes: no crash, and what comes out can be written and read again
        std::string text;
        for (int i = random.below(120); i > 0; i--) text += random.chance(0.7) ? "0123456789., %#"[random.below(15)] : char(random.below(256));
        const std::vector<RecentHost> hosts = read_recent(text);
        CHECK(hosts.size() <= 6 && read_recent(write_recent(hosts)) == hosts);
    }
}
