// The panel in the wrist menu: every page in every state, every button that is shown, and nothing wider
// or higher than the place it has.
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <functional>
#include <iterator>
#include <set>
#include <tuple>

#include "game/panel/layout.hpp"
#include "game/panel/model.hpp"
#include "game/panel/text.hpp"
#include "net/endpoint.hpp"
#include "net/names.hpp"
#include "net/random.hpp"
#include "testing.hpp"

using namespace coop;
using namespace coop::panel;
using mod::session::State;
using What = Command::What;
using Page = Model::Page;
using Back = mod::Reunion::Step;

namespace {

struct Heard final : Wishes {
    std::vector<std::string> calls;
    bool can_be_kept = true;
    void host() override { calls.push_back("host"); }
    void join(const std::string& address) override { calls.push_back("join " + address); }
    void leave() override { calls.push_back("leave"); }
    void stop_waiting() override { calls.push_back("stop waiting"); }
    void kick(net::PeerId player) override { calls.push_back("kick " + std::to_string(player)); }
    void search(bool on) override { calls.push_back(on ? "search" : "stop"); }
    bool rename(const std::string& name) override {
        calls.push_back("rename " + name);
        return can_be_kept;
    }
    bool show_own_body(bool on) override { return calls.push_back(on ? "body on" : "body off"), can_be_kept; }
    bool set_friendly_fire(bool on) override { return calls.push_back(on ? "fire on" : "fire off"), can_be_kept; }
    bool set_respawns(run::Respawns r) override { return calls.push_back(std::string("respawns ") + run::word_for(r)), can_be_kept; }
    bool set_mod_alone(bool on) override { return calls.push_back(on ? "mod on" : "mod off"), can_be_kept; }
    bool set_score_note(bool on) override { return calls.push_back(on ? "note on" : "note off"), can_be_kept; }
    bool set_streamer(bool on) override { return calls.push_back(on ? "streamer on" : "streamer off"), can_be_kept; }
    void switch_on(const std::string& feature) override { calls.push_back("on " + feature); }
    std::string stays_because;
    void wait_for_host(bool on) override { calls.push_back(on ? "wait" : "wait no more"); }
    std::string go_on() override {
        calls.push_back("go on");
        return stays_because;
    }
    void forget_run() override { calls.push_back("forget"); }
    std::string all() {
        std::string out;
        for (const std::string& c : calls) out += (out.empty() ? "" : " | ") + c;
        calls.clear();
        return out;
    }
};

std::string in_one_line(std::string text) {
    std::replace(text.begin(), text.end(), '\n', ' ');
    return text;
}

std::vector<Button> buttons_of(const View& v) {
    std::vector<Button> all = v.buttons;
    for (const auto* rows : {&v.hidden, &v.rows})
        for (const Row& r : *rows)
            if (!r.button.label.empty()) all.push_back(r.button);
    all.insert(all.end(), v.foot.begin(), v.foot.end());
    if (v.keys == View::Keys::Numbers)
        for (const int key : kKeys) all.push_back({key_label(key), {What::Key, key, {}}});
    if (v.keys == View::Keys::Letters) {
        for (const Letter& l : kLetters) all.push_back({v.capitals ? l.capital : l.small, {What::Letter, 0, v.capitals ? l.capital : l.small}});
        all.insert(all.end(), {{"Shift", {What::Key, Command::kShift, {}}}, {"Space", {What::Letter, 0, " "}}, {"Del", {What::Key, Command::kDelete, {}}}});
    }
    return all;
}

struct Bench {
    Heard heard;
    Model model{heard};
    Facts facts;
    double now = 100;

    const View& look() {
        now += 0.0139;
        model.update(facts, now);
        return model.view();
    }
    /// Presses the button with this label. False: there is none.
    bool press(std::string_view label) {
        for (const Button& b : buttons_of(look()))
            if (b.label == label) {
                model.press(b.command);
                look();
                return true;
            }
        return false;
    }
    /// With the keys that there are: the colon comes from the key with the dot.
    void type(std::string_view text) {
        for (const char c : text) {
            const int key = c == '.' || c == ':' ? int(Command::kDot) : c - '0';
            CHECK(press(key_label(key)));
        }
    }
    std::string labels() {
        std::string out;
        for (const Button& b : buttons_of(look()))
            if (b.command.what != What::Key && b.command.what != What::Letter) out += (out.empty() ? "" : ", ") + b.label;
        return out;
    }
    /// Presses the key of each letter; what comes out is up to the panel. "^": shift.
    void type_name(std::string_view keys) {
        for (const char one : keys) {
            const std::string key(1, one);
            const auto letter = std::find_if(std::begin(kLetters), std::end(kLetters), [&](const Letter& l) { return key == l.small; });
            CHECK_MSG(press(key == "^" ? "Shift" : key == " " ? "Space" : letter == std::end(kLetters) ? "" : look().capitals ? letter->capital : letter->small), "no key for %s", key.c_str());
        }
    }
    std::string rows() {
        std::string out;
        for (const Row& r : look().rows) out += (out.empty() ? "" : " / ") + r.name + " (" + r.detail + ")";
        return out;
    }
    void play_with(State state, int others = 1) {
        facts.state = state;
        const bool hosting = state == State::Hosting;
        facts.players = {{0, "Hanna", hosting ? 0 : 0.0231, true, hosting, false}};
        const char* names[] = {"Ayse", "Bob", "Cem"};
        for (int i = 0; i < others; i++) facts.players.push_back({net::PeerId(i + 1), names[i], 0.0402 + i * 0.01, false, !hosting && i == 0, false});
    }
};

const char* const kLongName = "WWWWWWWW MMMMMMMM WWWWWWWW MMMMM";  // as long and wide as names can be
const char* const kCommand = "<size=900>Captain Meatball";

/// Everything has room where it stands.
void check_fits(const View& v, const char* where) {
    if (!v.open) return;
    auto lines_fit = [&](const std::string& text, float size, int most) {
        CHECK_MSG(lines_of(text) <= most, "%s: %d lines: %s", where, lines_of(text), text.c_str());
        std::string_view rest = text;
        while (!rest.empty()) {
            const size_t end = std::min(rest.find('\n'), rest.size());
            CHECK_MSG(width(rest.substr(0, end), size) <= kRoom + 1e-3f, "%s: too wide: %s", where, std::string(rest.substr(0, end)).c_str());
            rest.remove_prefix(std::min(end + 1, rest.size()));
        }
    };
    CHECK_MSG(!v.title.empty(), "%s: no title", where);
    lines_fit(v.title, kTitleFont, kMostTitleLines);
    lines_fit(v.info, kSmallFont, kMostInfoLines);
    lines_fit(v.heading, kSmallFont, 1);
    lines_fit(v.background, kSmallFont, 1);
    lines_fit(v.entry, v.entry_size, 1);
    CHECK_MSG(v.entry.empty() || v.entry_size >= 4, "%s: the address is written in %.1f", where, v.entry_size);
    CHECK(int(v.buttons.size()) <= kMostButtons && int(v.rows.size()) <= kMostRows && int(v.foot.size()) <= kMostFoot);
    std::vector<Row> rows = v.hidden;
    rows.insert(rows.end(), v.rows.begin(), v.rows.end());
    for (const Row& r : rows) {
        CHECK_MSG(r.font >= 3 && r.font <= kSmallFont && width(r.name + (r.detail.empty() ? "" : kRowBlank + r.detail), r.font) <= row_room(r) + 1e-3f,
                  "%s: row too wide: %s %s", where, r.name.c_str(), r.detail.c_str());
        CHECK_MSG(!r.name.ends_with("…") || width(r.name, r.font) >= 4, "%s: nothing left of a name beside %s", where, r.detail.c_str());
    }
    auto label_fits = [&](const std::string& label, float room, float size) {
        CHECK_MSG(width(label, size) <= room - 2 * kLabelMargin, "%s: label too wide: %s", where, label.c_str());
    };
    for (const Button& b : v.buttons) label_fits(b.label, kButtonWidth, kButtonFont);
    for (const Row& r : rows) label_fits(r.button.label, kSmallButtonWidth, kSmallFont);
    for (const Button& b : v.foot) label_fits(b.label, kFootWidth, kButtonFont);
    if (v.keys == View::Keys::Numbers)
        for (const int key : kKeys) label_fits(key_label(key), kKeyWidth, kButtonFont);
    if (v.keys == View::Keys::Letters)
        for (const Button& key : buttons_of(v))
            if (key.command.what == What::Letter) label_fits(key.label, key.label == "Space" ? 2 * kLetterWidth : kLetterWidth, kButtonFont);
    CHECK_MSG(height(v) <= kPanelHeight, "%s: %.1f high", where, height(v));
}

/// Everything has a place of its own on the panel, and every button that the page has is there.
void check_places(const View& v, const char* where) {
    if (!v.open) return;
    const Layout layout = lay_out(v);
    CHECK_MSG(layout.height == height(v) && layout.height <= kPanelHeight, "%s: %.1f high", where, layout.height);
    auto covers = [](const Box& a, const Box& b) {
        const float touch = 1e-3f;
        return a.x + touch < b.x + b.width && b.x + touch < a.x + a.width && a.y + touch < b.y + b.height && b.y + touch < a.y + a.height;
    };
    std::vector<Button> there;
    const Box* ground = nullptr;
    for (size_t i = 0; i < layout.pieces.size(); i++) {
        const Piece& p = layout.pieces[i];
        const Box& b = p.box;
        CHECK_MSG(b.width > 0 && b.height > 0 && b.x >= kInset && b.y >= kInset && b.x + b.width <= kPanelWidth - kInset && b.y + b.height <= layout.height - kInset,
                  "%s: outside: %s at %.1f %.1f, %.1f x %.1f", where, p.text.c_str(), b.x, b.y, b.width, b.height);
        if (p.kind == Piece::Kind::Shade) ground = &b;
        if (p.kind == Piece::Kind::Button || p.kind == Piece::Kind::SmallButton) there.push_back({p.text, p.command});
        // A "<" is a command to the text. The only one makes what stands behind it weaker.
        const size_t weak = p.text.find("<alpha=#99>");
        CHECK_MSG(p.text.find('<') == weak && (weak == p.text.npos || p.text.find('<', weak + 1) == p.text.npos), "%s: a command: %s", where, p.text.c_str());
        // The lines of the font are 1.3 of its size apart.
        if (p.kind != Piece::Kind::Shade && p.kind != Piece::Kind::Line)
            CHECK_MSG(p.font >= 3 && b.height >= float(lines_of(p.text)) * p.font * 1.3f, "%s: too low for %s", where, p.text.c_str());
        for (size_t k = i + 1; k < layout.pieces.size(); k++)
            CHECK_MSG(p.kind == Piece::Kind::Shade || !covers(b, layout.pieces[k].box), "%s: %s covers %s", where, p.text.c_str(), layout.pieces[k].text.c_str());
    }
    CHECK((v.rows.empty() && v.hidden.empty()) == (ground == nullptr));
    std::vector<Button> wanted = buttons_of(v);
    auto order = [](const Button& a, const Button& b) { return std::tie(a.label, a.command.number, a.command.text) < std::tie(b.label, b.command.number, b.command.text); };
    std::sort(there.begin(), there.end(), order);
    std::sort(wanted.begin(), wanted.end(), order);
    CHECK_MSG(there == wanted, "%s: %d buttons of %d", where, int(there.size()), int(wanted.size()));
}

/// Facts of all kinds: every state with many and few players, long names, bad news, features that are off, and addresses that nobody is to read.
void for_all_facts(const std::function<void(const Facts&, const char*)>& f) {
    for (int state = 0; state <= int(State::Reconnecting); state++) {
        for (int all = 0; all < 8; all++) {
            const int variant = all & 3;
            Bench b;
            const bool much = (variant & 1) != 0, bad = (variant & 2) != 0;
            const State s = State(state);
            if (s == State::Hosting || s == State::Connected || s == State::Leaving) b.play_with(s, much ? 3 : bad ? 0 : 1);
            Facts& facts = b.facts;
            facts.state = s;
            facts.target = "192.168.100.200";
            facts.seconds_left = 59.4;
            facts.last_host = much ? "192.168.100.200:50000" : "192.168.1.20:47777";
            facts.my_addresses = {net::ipv4(192, 168, 100, 200)};
            facts.my_name = "Player 57";
            facts.recent = {{"Hanna", "192.168.1.20"}};
            // A run that goes on another day, in each of its states.
            const int which = state * 4 + variant;
            facts.run = {.there = which % 5 != 4, .mine = which % 3 == 2, .with = much ? kLongName : bad ? kCommand : "Hanna", .place = much ? "Warehouse of the bunker, west wing" : "Habs",
                         .players = 1 + which % 4, .can_go_on = which % 7 != 6, .step = Back(1 + which % 7), .seconds = 4.2};
            facts.attempt = !bad;  // with a run of his own and without one
            facts.streamer = (all & 4) != 0;
            if (much) {
                facts.my_name = kLongName;
                facts.has_a_name = true;
                facts.recent.clear();
                for (int i = 0; i < 6; i++) facts.recent.push_back({i == 1 ? "" : kLongName, "100.100.200.20" + std::to_string(i) + ":48000"});
                facts.my_addresses.push_back(net::ipv4(100, 100, 200, 200));
                facts.my_port = 65000;
                facts.doing = "Waiting for the others to arrive in the hangar of the bunker";
                facts.own_run = true;
                facts.rules = {false, run::Respawns::Relaxed, run::Respawns::Strict};
                facts.alone = Facts::Alone::Later;
                for (Facts::Player& p : facts.players) p.name = kLongName, p.round_trip = p.me ? 0 : 9.999;
                for (int i = 0; i < 9; i++) facts.games.push_back({kLongName, "10.0.0." + std::to_string(i + 1), 4, 4, i % 3 != 1, i % 3 != 2});
                for (int i = 0; i < 12; i++) facts.stopped.push_back({i == 0 ? "local player" : "enemies", i == 1 ? "not possible" : "by you", i != 1});
            }
            if (bad && !much) {  // and everybody calls himself like a command
                facts.my_name = kCommand;
                facts.has_a_name = true;
                facts.recent = {{kCommand, "192.168.1.20"}};
                facts.games = {{kCommand, "10.0.0.1", 1, 4, true, true}};
                facts.doing = "Waiting for " + std::string(kCommand);
                for (Facts::Player& p : facts.players) p.name = kCommand;
            }
            if (bad) {
                facts.problem = "The host has version 200522 of the game, you have 200611. " + std::string(kLongName);
                facts.why_not = "Finish the introduction of the game first: hosting and joining work after it.";
                for (Facts::Player& p : facts.players) p.silent = !p.me;
                facts.offline = much;
                facts.stopped = {{"items", "errors", true}};
            }
            char where[60];
            std::snprintf(where, sizeof where, "state %d%s%s%s", state, facts.streamer ? " streamer" : "", much ? ", much" : "", bad ? ", bad" : "");
            f(facts, where);
        }
    }
}

}  // namespace

TEST(Panel_OpensAndCloses) {
    Bench b;
    CHECK(!b.look().open && b.look() == View());
    b.facts.state = State::Idle;
    CHECK(!b.model.update(b.facts, b.now));  // nothing to draw
    b.model.toggle();
    CHECK(b.model.update(b.facts, b.now) && b.model.view().open);
    CHECK(!b.model.update(b.facts, b.now));  // and nothing new
    b.press("Options");
    b.model.toggle();
    CHECK(!b.look().open);
    b.model.toggle();
    CHECK(b.look().open && b.model.page() == Page::Main);  // begins at the beginning
    b.model.close();
    b.model.close();
    CHECK(!b.look().open);
    b.model.press({What::Host, 0, {}});  // no button is there
    CHECK(b.heard.calls.empty());
}

TEST(Panel_WaitsInTheClosedWristMenu) {
    Bench b;
    CHECK(!b.model.waits(false, b.now));  // closed: the session may still have to hear something
    b.model.toggle();
    b.press("Join by address");
    b.press("1");
    b.press("2");
    CHECK(!b.model.waits(true, b.now));
    CHECK(b.model.waits(false, b.now + 1) && b.model.waits(false, b.now + 50));
    CHECK(!b.model.waits(true, b.now + 55) && b.look().entry == "12_");  // and there it is again
    b.facts.state = State::Idle;
    b.press("Back");
    b.press("Search");
    b.facts.state = State::Searching;
    b.look();
    b.heard.calls.clear();
    CHECK(!b.model.waits(true, b.now) && b.model.waits(false, b.now + 59));
    CHECK(!b.model.waits(false, b.now + 61) && !b.model.open());
    CHECK(!b.look().open);
    CHECK_EQ(b.heard.all(), std::string("stop"));  // nobody looks at what the search finds
}

TEST(Panel_PlacesAsTheOwnerWantsThem) {
    View v;
    v.open = true;
    v.title = "Your game";
    v.buttons = {{"Leave", {}}};
    v.heading = "Players, 2 of 4";
    v.rows = {{"Hanna", "host, you", {}}, {"Ayse", "", {"Kick", {}}}};
    v.foot = {{"Options", {}}};
    const Layout l = lay_out(v);
    REQUIRE(l.pieces.size() == 9);
    using Kind = Piece::Kind;
    const Kind kinds[] = {Kind::Text, Kind::Button, Kind::Text, Kind::Shade, Kind::Text, Kind::Line, Kind::Text, Kind::SmallButton, Kind::Button};
    for (size_t i = 0; i < 9; i++) CHECK_MSG(l.pieces[i].kind == kinds[i], "%d", int(i));
    CHECK(l.pieces[0].box == (Box{5, 5, 51, kTitleFont * kLineHeight}));
    CHECK(l.pieces[1].box.x == 8.5f && l.pieces[1].box.width == 44 && l.pieces[1].box.height == 9);
    CHECK_EQ(l.pieces[4].text, std::string("Hanna  <alpha=#99>host, you"));
    CHECK(l.pieces[4].box.width == 49 && l.pieces[6].box.width == 33);  // more room for whoever has no button
    CHECK(l.pieces[6].box.y == l.pieces[4].box.y + 8.3f && l.pieces[7].box == (Box{40, l.pieces[6].box.y + 1, 15, 6}));
    CHECK(l.pieces[8].box.width == 24 && l.height == l.pieces[8].box.y + 8 + 5);
}

TEST(Panel_MainPage) {
    Bench b;
    b.model.toggle();
    CHECK_EQ(b.labels(), std::string("Host, Join by address, Search, Options"));
    CHECK(b.look().title == "Not connected" && b.look().info == "No Wi-Fi");
    b.facts.my_addresses = {net::ipv4(192, 168, 1, 30), net::ipv4(10, 0, 0, 5), net::ipv4(100, 64, 1, 2)};
    CHECK_EQ(b.look().info, std::string("My address 192.168.1.30\nTailscale 100.64.1.2"));
    b.facts.problem = "Nobody answers at that address.";
    CHECK_EQ(b.look().title, std::string("Nobody answers at that\naddress."));
    b.facts.stopped = {{"items", "errors", true}, {"sound", "crashed", true}};
    CHECK(b.look().info.ends_with("\nOff: items, sound"));
    b.press("Host");
    CHECK_EQ(b.heard.all(), std::string("host"));
}

/// With a port of one's own friends have to type it, so it must be there to the last digit.
TEST(Panel_MyAddressWithAPort) {
    Bench b;
    b.model.toggle();
    b.facts.my_port = 48000;
    b.facts.my_addresses = {net::ipv4(10, 0, 0, 5), net::ipv4(100, 64, 1, 2)};
    CHECK_EQ(b.look().info, std::string("My address 10.0.0.5:48000\nTailscale 100.64.1.2:48000"));
    b.facts.my_addresses = {net::ipv4(192, 168, 100, 200), net::ipv4(100, 100, 200, 200)};  // the word in front gives way
    CHECK_EQ(b.look().info, std::string("Wi-Fi 192.168.100.200:48000\nVPN 100.100.200.200:48000"));
    b.play_with(State::Hosting, 3);
    b.facts.doing = "Waiting for the others";
    CHECK_EQ(b.look().info, std::string("Waiting for the others\nWi-Fi 192.168.100.200:48000\nVPN 100.100.200.200:48000"));
    b.facts.my_port = net::kDefaultPort;  // nobody has to type the usual one
    CHECK_EQ(b.look().info, std::string("Waiting for the others\nMy address 192.168.100.200\nTailscale 100.100.200.200"));
}

TEST(Panel_WhyNotIsTheAnswer) {
    Bench b;
    b.model.toggle();
    b.facts.why_not = "Finish the introduction first.";
    CHECK_EQ(b.look().title, std::string("Not connected"));  // nobody has asked
    for (const char* label : {"Host", "Join by address", "Search"}) {
        CHECK(b.press(label));
        CHECK_EQ(b.look().title, std::string("Finish the introduction\nfirst."));
        CHECK(b.heard.calls.empty() && b.model.page() == Page::Main);
        b.now += 9;
        CHECK_EQ(b.look().title, std::string("Not connected"));  // and it goes away again
    }
    b.press("Host");
    b.facts.why_not.clear();
    b.press("Host");
    CHECK_EQ(b.heard.all(), std::string("host"));
    CHECK_EQ(b.look().title, std::string("Not connected"));
}

TEST(Panel_TypingAnAddress) {
    Bench b;
    b.facts.last_host = "192.168.1.20:47777";
    b.model.toggle();
    b.press("Join by address");
    CHECK(b.look().keys == View::Keys::Numbers && b.look().entry == "192.168.1.20_" && b.look().entry_size == kEntryFont);
    CHECK_EQ(b.labels(), std::string("Join, Back"));
    b.press("Del");
    b.press("Del");
    b.press("3");
    b.press("0");
    CHECK_EQ(b.look().entry, std::string("192.168.1.30_"));
    b.press("Join");
    CHECK_EQ(b.heard.all(), std::string("join 192.168.1.30"));
    CHECK(b.model.page() == Page::Main);

    b.facts.last_host = "10.0.0.2:48000";  // another port than usual stays
    b.press("Join by address");
    CHECK_EQ(b.look().entry, std::string("10.0.0.2:48000_"));
    for (int i = 0; i < 30; i++) b.press("Del");
    CHECK_EQ(b.look().entry, std::string("_"));
    b.press("Join");
    CHECK(b.look().title == "This is not an address." && b.heard.calls.empty() && b.model.page() == Page::Address);
    b.press("1");
    CHECK_EQ(b.look().title, std::string("Address of the host"));  // typing takes the answer away
    for (int i = 0; i < 40; i++) b.press("9");
    CHECK(b.look().entry == "1" + std::string(20, '9') + "_" && b.look().entry_size < kEntryFont);
    b.press("Join");
    CHECK(b.heard.calls.empty());
    for (const char* bad : {"0.0.0.0", "255.255.255.255", "1.2.3", "1.2.3.", "1.2..3", "1.2.3.999", "1.2.3.4:", "1.2.3.4:99999", "1.2.3.4:5."}) {
        for (int i = 0; i < 30; i++) b.press("Del");
        b.type(bad);
        CHECK_EQ(b.look().entry, bad + std::string("_"));
        b.press("Join");
        CHECK_MSG(b.heard.calls.empty() && b.model.page() == Page::Address, "%s", bad);
    }
    b.press("Back");
    CHECK(b.model.page() == Page::Main && b.heard.calls.empty());
    b.model.press({What::Key, 5, {}});  // no keys there
    b.press("Join by address");
    CHECK_EQ(b.look().entry, std::string("10.0.0.2:48000_"));
}

/// A host with another port than usual can be typed: behind a whole address the dot is a colon.
TEST(Panel_TypingAPort) {
    Bench b;
    b.model.toggle();
    b.press("Join by address");
    b.type("192.168.100.200:48000");
    CHECK(b.look().entry == "192.168.100.200:48000_" && b.look().entry_size >= 4);
    b.press("Join");
    CHECK_EQ(b.heard.all(), std::string("join 192.168.100.200:48000"));
    b.press("Join by address");
    b.type("10.0.0.7:");
    b.press("Del");
    CHECK_EQ(b.look().entry, std::string("10.0.0.7_"));
    b.press("Join");
    CHECK_EQ(b.heard.all(), std::string("join 10.0.0.7"));
}

/// The host hears nothing of a search. So whoever searches has to read who of the two needs another version, whatever the host is called.
TEST(Panel_SearchSaysTheVersions) {
    Bench b;
    b.model.toggle();
    b.press("Search");
    b.facts.state = State::Searching;
    for (const char* name : {"Hanna", "Ada Lovelace", kLongName, "WWWWWWWW MMMMMMMM WWWWWWWW MMMMX", "محمد عبدالرحمن الأحمد", "王小明王小明王小明王小明王小明"})
        for (const char* differs : {"mod 0.2.1, you 0.3.0", "mod 0.10.12, you 0.10.13", "other game version", "other version"}) {
            b.facts.games = {{name, "192.168.1.40:47777", 1, 4, false, true, differs}, {"Nora", "192.168.1.41:47777", 1, 4, true, true, ""}};
            const View& v = b.look();
            check_fits(v, name);
            CHECK_MSG(v.rows[0].detail == differs && width(v.rows[0].name, v.rows[0].font) >= 4, "%s: %s", name, b.rows().c_str());
            CHECK(v.rows[0].button.label.empty());
        }
    b.facts.games[0].differs = "mod WWWWWWWWWWWWWWWWWWWWWWWW, you 0.3.0";  // somebody's own build
    check_fits(b.look(), "a version without end");
    CHECK_EQ(b.look().rows[0].detail, std::string("other version"));
    b.facts.games[0] = {"Ada Lovelace", "192.168.1.40:47777", 1, 4, false, true, "mod 0.2.1, you 0.3.0"};
    CHECK_EQ(b.look().rows[0].name, std::string("Ada Lovelace"));  // twelve letters are not cut
}

TEST(Panel_KeysAreLaidOutLikeAPhone) {
    std::string all;
    for (const int key : kKeys) all += key_label(key);
    CHECK_EQ(all, std::string("123456789. :0Del"));
    CHECK_EQ(std::string(key_label(13)), std::string());
}

TEST(Panel_Search) {
    Bench b;
    b.model.toggle();
    b.press("Search");
    CHECK_EQ(b.heard.all(), std::string("search"));
    b.facts.state = State::Searching;
    CHECK(b.look().title == "Games near you" && b.look().background == "searching" && b.look().rows.empty());
    b.facts.games = {{"Hanna", "192.168.1.40:47777", 1, 4, true, true}, {"Old", "192.168.1.41:47777", 2, 4, false, true}, {"Full", "192.168.1.42:47777", 4, 4, true, false}};
    CHECK_EQ(b.rows(), std::string("Hanna (1 of 4) / Old (other version) / Full (full)"));
    b.facts.games[1].differs = "mod 0.2.1, you 0.3.0";
    CHECK_EQ(b.rows(), std::string("Hanna (1 of 4) / Old (mod 0.2.1, you 0.3.0) / Full (full)"));
    CHECK_EQ(b.labels(), std::string("Join, Join, Back"));  // one of the four who has crashed gets back into a full one
    CHECK_EQ(b.look().background, std::string("searching"));  // it goes on
    CHECK(b.heard.calls.empty());
    b.press("Join");
    CHECK_EQ(b.heard.all(), std::string("join 192.168.1.40:47777 | stop"));
    b.facts.state = State::Connecting;
    b.facts.target = "192.168.1.40";
    CHECK(b.model.page() == Page::Main && b.look().title == "Asking 192.168.1.40" && b.labels() == "Cancel, Options");
    b.press("Cancel");
    CHECK_EQ(b.heard.all(), std::string("leave"));
    b.facts.state = State::Searching;
    b.press("Search");
    b.heard.calls.clear();
    b.model.press(b.look().rows[2].button.command);
    CHECK_EQ(b.heard.all(), std::string("join 192.168.1.42:47777"));

    // The search ends with its page, whichever way that goes.
    for (int way = 0; way < 2; way++) {
        b.facts.state = State::Idle;
        b.press("Search");
        b.facts.state = State::Searching;
        b.look();
        b.heard.calls.clear();
        if (way == 0) b.press("Back");
        else b.model.close();
        b.look();
        CHECK(!b.heard.calls.empty() && b.heard.calls[0] == "stop");
        b.facts.state = State::Idle;
        b.look();
        b.heard.calls.clear();
        b.look();
        CHECK(b.heard.calls.empty());
    }
    b.model.toggle();
    b.press("Search");
    b.facts.problem = "There is no network.";
    CHECK(b.look().title == "There is no network." && b.look().background.empty());
}

/// It ends when he joins somebody. He is asked, once, whichever way he wants to join.
TEST(Panel_AsksBeforeARunOfHisOwnIsGivenUp) {
    Bench b;
    b.facts.own_run = true;
    b.facts.last_host = "192.168.1.30";
    b.model.toggle();
    const auto asked = [&] {
        CHECK(b.heard.calls.empty());
        CHECK(b.look().title == "Give up your own run?" && in_one_line(b.look().info) == "It ends when you join, and you may lose what you carry." && b.labels() == "Join, Stay");
    };
    b.press("Join by address");
    b.press("Join");
    asked();
    b.press("Stay");
    CHECK(b.heard.calls.empty() && b.model.page() == Page::Main);
    b.press("Join by address");
    b.press("Join");
    b.press("Join");
    CHECK_EQ(b.heard.all(), std::string("join 192.168.1.30"));
    CHECK(b.model.page() == Page::Main);

    b.press("Search");
    b.facts.state = State::Searching;
    b.facts.games = {{"Hanna", "192.168.1.40:47777", 1, 4, true, true}};
    b.look();
    b.heard.calls.clear();
    b.press("Join");
    CHECK_EQ(b.heard.all(), std::string("stop"));  // the search ends with its page, and the question knows whom he meant
    b.facts.state = State::Idle;
    b.facts.games.clear();
    asked();
    b.facts.why_not = "Wait until the scene is loaded.";
    b.press("Join");
    CHECK(b.heard.calls.empty() && b.look().title == "Wait until the scene is\nloaded.");
    b.facts.why_not.clear();
    b.press("Join");
    CHECK_EQ(b.heard.all(), std::string("join 192.168.1.40:47777"));

    // His run has ended while the question stood there. And nobody else is asked: not the host, not without a run.
    b.press("Join by address");
    b.press("Join");
    asked();
    b.facts.own_run = false;
    CHECK(b.look().title == "Not connected" && b.model.page() == Page::Main);
    b.press("Join by address");
    b.press("Join");
    CHECK_EQ(b.heard.all(), std::string("join 192.168.1.30"));
    b.facts.own_run = true;
    b.press("Host");
    CHECK_EQ(b.heard.all(), std::string("host"));
}

TEST(Panel_PlayersForTheHost) {
    Bench b;
    b.play_with(State::Hosting, 0);
    b.model.toggle();
    CHECK(b.look().title == "Your game is open" && b.look().heading == "Players, 1 of 4" && b.rows() == "Hanna (host, you)");
    CHECK_EQ(b.labels(), std::string("Leave, Options"));
    b.press("Leave");  // alone: no question
    CHECK_EQ(b.heard.all(), std::string("leave"));
    b.play_with(State::Hosting, 2);
    CHECK_EQ(b.rows(), std::string("Hanna (host, you) / Ayse (40 ms) / Bob (50 ms)"));
    CHECK_EQ(b.labels(), std::string("Leave, Kick, Kick, Options"));
    b.facts.players[2].silent = true;
    CHECK_EQ(b.rows(), std::string("Hanna (host, you) / Ayse (40 ms) / Bob (away)"));
    b.facts.players[0].watching = b.facts.players[1].watching = b.facts.players[2].watching = true;  // out until the next level
    CHECK_EQ(b.rows(), std::string("Hanna (host, you, watching) / Ayse (watching) / Bob (away)"));
    b.facts.players[0].watching = b.facts.players[1].watching = b.facts.players[2].watching = false;

    b.press("Kick");
    CHECK(b.look().title == "Kick Ayse?" && b.labels() == "Kick, No");
    b.press("No");
    CHECK(b.heard.calls.empty() && b.model.page() == Page::Main);
    b.press("Kick");
    b.press("Kick");
    CHECK_EQ(b.heard.all(), std::string("kick 1"));
    b.press("Kick");
    b.facts.players.erase(b.facts.players.begin() + 1);  // leaves while the question stands there
    CHECK(b.look().title == "Your game" && b.model.page() == Page::Main);
    b.model.press({What::Kick, 1, {}});  // the press was under way
    CHECK(b.heard.calls.empty());

    b.press("Leave");
    CHECK(b.look().title == "End the game for\neverybody?" && b.labels() == "End it, Stay");
    b.press("Stay");
    CHECK(b.heard.calls.empty());
    b.press("Leave");
    b.press("End it");
    CHECK_EQ(b.heard.all(), std::string("leave"));
}

TEST(Panel_PlayersForAGuest) {
    Bench b;
    b.play_with(State::Connected, 2);
    b.facts.doing = "On the way to the hangar";
    b.model.toggle();
    CHECK(b.look().title == "The game of Hanna" && b.look().info == "On the way to the hangar");
    CHECK_EQ(b.rows(), std::string("Hanna (host, 23 ms) / Ayse (you) / Bob (50 ms)"));
    CHECK_EQ(b.labels(), std::string("Leave, Options"));  // nobody to kick
    b.facts.doing = "The host is at the results. You join at the next level.";
    CHECK_EQ(b.look().info, std::string("The host is at the results. You\njoin at the next level."));
    b.model.press({What::AskKick, 2, {}});
    b.model.press({What::Kick, 2, {}});
    CHECK(b.heard.calls.empty() && b.model.page() == Page::Main);
    b.press("Leave");
    CHECK(b.look().title == "Leave the game?" && b.labels() == "Leave, Stay");
    b.facts.state = State::Reconnecting;  // is lost in the same moment
    b.facts.players.clear();
    b.facts.seconds_left = 42.3;
    b.facts.doing.clear();
    CHECK(b.look().title == "The host is lost" && b.look().info == "Trying to get back in, 43 s" && b.labels() == "Stop waiting, Options");
    b.press("Stop waiting");
    CHECK_EQ(b.heard.all(), std::string("stop waiting"));
    b.facts.state = State::Leaving;
    CHECK(b.look().title == "Leaving" && b.labels() == "Options");
    b.facts.state = State::Starting;
    CHECK(b.look().title == "Opening the game" && b.labels() == "Cancel, Options");
}

/// He reads that he is away, for how long he is still waited for, and has a button for it. And before he hosts in what is left of a level he reads that it is empty.
TEST(Panel_TheHostIsAway) {
    Bench b;
    b.play_with(State::Connected, 2);
    b.facts.doing = "The host is away";
    b.model.toggle();
    b.model.press({What::GiveUpHost, 0, {}});  // he is there
    CHECK(b.heard.calls.empty() && b.labels() == "Leave, Options");
    b.facts.players[0].silent = true;
    for (const auto& [seconds, text] : {std::pair{297.0, "4:57"}, {61.2, "1:02"}, {9.0, "0:09"}}) {
        b.facts.seconds_left = seconds;
        CHECK_EQ(b.look().title, std::string("Hanna is away"));
        CHECK_EQ(b.look().info, "You wait " + std::string(text) + " more. Everything\nof the host's stands still.");
        CHECK_EQ(b.labels(), std::string("Stop waiting, Options"));
    }
    // His name has the shapes that are said beside it, here as in every other line.
    const std::string hers = std::exchange(b.facts.players[0].name, letters::alone("田中直樹", letters::Shapes::Japan));
    CHECK_MSG(b.look().title.find(letters::alone("田中直樹", letters::Shapes::Japan) + " is away") != std::string::npos, "%s", b.look().title.c_str());
    b.facts.players[0].silent = false;
    CHECK_MSG(b.look().title.find("The game of " + letters::alone("田中直樹", letters::Shapes::Japan)) != std::string::npos, "%s", b.look().title.c_str());
    b.facts.players[0].name = hers;
    b.facts.players[0].silent = false, b.facts.players[1].silent = true;  // my own number does not make the host silent
    CHECK_EQ(b.labels(), std::string("Leave, Options"));
    b.facts.players[0].silent = true;
    b.press("Stop waiting");
    CHECK_EQ(b.heard.all(), std::string("stop waiting"));

    const std::string empty = "This level is empty now: what was in it was the host's.";
    for (const State s : {State::Reconnecting, State::Idle}) {
        b.facts.state = s;
        b.facts.players.clear();
        b.facts.doing = empty;
        CHECK_MSG(b.look().info.starts_with("This level is empty now: what\nwas in it was the host's.\n"), "%s", b.look().info.c_str());
    }
    CHECK(b.labels().starts_with("Host, "));
    b.facts.doing.clear();
    CHECK(!b.look().info.starts_with("This level"));
}

/// It is his own network that is gone: he reads that, and does not wait for somebody who sits there and plays.
TEST(Panel_ItIsHisOwnNetwork) {
    Bench b;
    b.play_with(State::Connected, 2);
    b.facts.offline = true;  // for a moment: nobody is silent yet
    b.model.toggle();
    CHECK(b.look().title == "The game of Hanna" && b.labels() == "Leave, Options");
    b.facts.players[0].silent = true;
    b.facts.seconds_left = 272;
    CHECK(b.look().title == "You have no network" && b.look().info == "You wait 4:32 more. Everything\nof the host's stands still.");
    CHECK_EQ(b.labels(), std::string("Stop waiting, Options"));
    b.facts.offline = false;
    CHECK_EQ(b.look().title, std::string("Hanna is away"));

    // The host: his guests wait for him.
    Bench h;
    h.play_with(State::Hosting, 2);
    h.model.toggle();
    CHECK(h.look().title == "Your game" && h.labels().starts_with("Leave"));
    h.facts.offline = true;
    CHECK_EQ(h.look().title, std::string("You have no network"));
    CHECK_MSG(h.look().info.starts_with("The others wait for you, 5\nminutes at most."), "%s", h.look().info.c_str());
    CHECK(h.labels().starts_with("Leave"));
    h.facts.players.resize(1);  // nobody is there
    CHECK_EQ(h.look().title, std::string("Your game is open"));
}

TEST(Panel_RoundTripsStandStillForAMoment) {
    Bench b;
    b.play_with(State::Hosting, 1);
    b.facts.players[1].round_trip = 0;
    b.model.toggle();
    CHECK_EQ(b.rows(), std::string("Hanna (host, you) / Ayse ()"));
    b.facts.players[1].round_trip = 0.05;  // the first number does not wait
    CHECK_EQ(b.rows(), std::string("Hanna (host, you) / Ayse (50 ms)"));
    int changes = 0;
    for (int i = 0; i < 720; i++) {  // ten seconds
        b.facts.players[1].round_trip = 0.03 + (i % 40) * 0.001;
        b.now += 0.0139;
        changes += b.model.update(b.facts, b.now);
    }
    CHECK_MSG(changes >= 3 && changes <= 5, "%d changes", changes);
}

TEST(Panel_Options) {
    Bench b;
    b.facts.stopped = {{"items", "errors", true}, {"world", "not possible", false}};
    b.model.toggle();
    b.press("Options");
    b.facts.my_name = "Hanna";
    CHECK_EQ(b.rows(), std::string("Name (Hanna) / Show my body () / Friendly fire () / Respawns () / Mod when alone () / Leaderboard note () / Streamer mode () / items (errors) / world (not possible)"));
    CHECK_EQ(b.labels(), std::string("Change, On, On, Relaxed, On, On, Off, Turn on, Back"));
    b.facts.my_name = "Captain Meatball the <Second>";
    CHECK_EQ(b.look().rows[0].detail, std::string("Captain Me…"));  // here the word in front stays
    b.press("On");
    b.facts.own_body = false;
    b.press("Off");
    b.press("Turn on");
    CHECK_EQ(b.heard.all(), std::string("body off | body on | on items"));
    b.facts.state = State::Connected;  // stays open whatever happens
    b.look();
    CHECK(b.model.page() == Page::Options);
    b.facts.stopped.assign(8, {"bodies", "crashed", true});
    CHECK(b.look().rows.size() == 9 && b.look().background == "and 6 more switched off");
    // What has crashed once after hours of play goes on, and this page says so where there is room.
    b.facts.crashed = {"items", "sound", "world"};
    CHECK_EQ(b.look().rows.size(), size_t(9));
    b.facts.stopped.resize(1);
    CHECK_EQ(b.look().rows.size(), size_t(9));
    CHECK(b.look().rows[7].name == "bodies" && b.look().rows[8].name == "items" && b.look().rows[8].detail == "crashed, still on" && b.look().rows[8].button.label.empty());
    b.press("Back");
    CHECK(b.model.page() == Page::Main);
}

/// The switch is for the games that he hosts, and works in the middle of one. A guest reads what the host has chosen.
TEST(Panel_FriendlyFire) {
    Bench b;
    b.model.toggle();
    b.press("Options");
    const auto row = [&] { return b.look().rows[2]; };
    const auto turned = [&] {
        const Command c = row().button.command;
        b.heard.calls.clear();
        b.model.press(c);
        return b.heard.all();
    };
    for (const State s : {State::Idle, State::Searching, State::Starting, State::Hosting, State::Connecting, State::Reconnecting}) {
        if (s == State::Hosting) b.play_with(s, 2);
        else b.facts.players.clear();
        b.facts.state = s;
        CHECK(row().name == "Friendly fire" && row().detail.empty() && row().button.label == "On");
        CHECK_EQ(turned(), std::string("fire off"));
        b.facts.rules.friendly_fire = false;
        CHECK_EQ(row().button.label, std::string("Off"));
        CHECK_EQ(turned(), std::string("fire on"));
        b.facts.rules.friendly_fire = true;
    }
    const Command from_before = row().button.command;  // of a picture that he still sees
    for (const State s : {State::Connected, State::Leaving}) {
        b.play_with(s, 2);
        CHECK(row().name == "Friendly fire" && row().detail == "on, by the host" && row().button.label.empty());
        b.facts.rules.friendly_fire = false;
        CHECK_EQ(row().detail, std::string("off, by the host"));
        b.facts.rules.friendly_fire = true;
        b.model.press(from_before);
        CHECK(b.heard.calls.empty());
    }
    // With everything off that can be off the page has room for it.
    b.facts.stopped.assign(6, {"local player", "not possible", false});
    for (const State s : {State::Hosting, State::Connected}) {
        b.play_with(s, 3);
        check_fits(b.look(), "options with six features off");
        check_places(b.look(), "options with six features off");
        CHECK(b.look().rows.size() == 9 && b.look().rows[2].name == "Friendly fire" && b.look().background == "and 4 more switched off");
    }
}

/// How a dead player comes back: the host's, one after the other. In the middle of a level it says that it is for the next one.
TEST(Panel_Respawns) {
    using run::Respawns;
    Bench b;
    b.model.toggle();
    b.press("Options");
    const auto row = [&] { return b.look().rows[3]; };
    for (const State s : {State::Idle, State::Hosting}) {
        if (s == State::Hosting) b.play_with(s, 2);
        b.facts.state = s;
        for (const auto& [now, label, next] : {std::tuple{Respawns::Relaxed, "Relaxed", "respawns none"}, {Respawns::None, "None", "respawns strict"}, {Respawns::Strict, "Strict", "respawns relaxed"}}) {
            b.facts.rules.respawns = b.facts.rules.respawns_here = now;
            CHECK(row().name == "Respawns" && row().detail.empty() && row().button.label == label && row().font == kSmallFont);
            b.heard.calls.clear();
            b.model.press(row().button.command);
            CHECK_EQ(b.heard.all(), std::string(next));
        }
    }
    b.facts.rules.respawns_here = Respawns::Relaxed;
    CHECK(row().detail == "next level" && row().button.label == "Strict");
    check_fits(b.look(), "respawns from the next level on");
    const Command from_before = row().button.command;
    b.play_with(State::Connected, 2);
    CHECK(row().detail == "next level: strict" && row().button.label.empty());
    check_fits(b.look(), "a guest reads what comes with the next level");
    for (const Respawns r : {Respawns::None, Respawns::Strict, Respawns::Relaxed}) {
        b.facts.rules.respawns = b.facts.rules.respawns_here = r;
        CHECK(row().name == "Respawns" && row().detail == run::word_for(r) + std::string(", by the host"));
        check_fits(b.look(), "a guest reads the respawns");
    }
    b.heard.calls.clear();
    b.model.press(from_before);
    CHECK(b.heard.calls.empty());
    b.facts.state = State::Hosting;
    for (const int nonsense : {-1, 3, 200}) {
        b.model.press({What::Respawns, nonsense, {}});
        CHECK(b.heard.calls.empty());
    }
}

TEST(Panel_LeaderboardNote) {
    Bench b;
    b.model.toggle();
    b.press("Options");
    const auto row = [&] { return b.look().rows[5]; };
    CHECK(row().name == "Leaderboard note" && row().button.label == "On");
    b.model.press(row().button.command);
    CHECK_EQ(b.heard.all(), std::string("note off"));
    b.facts.score_note = false;
    CHECK_EQ(row().button.label, std::string("Off"));
    b.model.press(row().button.command);
    CHECK_EQ(b.heard.all(), std::string("note on"));
}

/// What he does here would go to a leaderboard. Before anything that ends that he is asked, once and in one question.
TEST(Panel_AsksBeforeAScoreIsSpoilt) {
    Bench b;
    b.facts.attempt = true;
    b.facts.last_host = "10.0.0.2";
    b.facts.recent = {{"Hanna", "10.0.0.7"}};
    b.facts.games = {{"Ayse", "10.0.0.8", 1, 4, true, true}};
    b.facts.alone = Facts::Alone::Off;
    b.model.toggle();
    const auto asked = [&](const char* with) {
        const std::string title = in_one_line(b.look().title);
        CHECK_MSG(title == "Your score will not count any more" && b.labels() == std::string(with) + ", Back" && b.heard.calls.empty(), "%s: %s, %s", with, title.c_str(), b.labels().c_str());
        check_fits(b.look(), with);
        check_places(b.look(), with);
    };
    CHECK(b.press("Host"));
    asked("Host all the same");
    CHECK(b.press("Back") && b.model.page() == Page::Main && b.heard.calls.empty());
    CHECK(b.press("Host") && b.press("Host all the same") && b.model.page() == Page::Main);
    CHECK_EQ(b.heard.all(), std::string("host"));
    CHECK(b.press("Join"));  // one of the hosts from before
    asked("Join all the same");
    CHECK(b.press("Join all the same") && b.heard.all() == "join 10.0.0.7");
    CHECK(b.press("Join by address") && b.press("Join"));
    asked("Join all the same");
    CHECK(b.press("Join all the same") && b.heard.all() == "join 10.0.0.2");
    CHECK(b.press("Search") && b.heard.all() == "search");  // looking around costs nothing
    b.facts.state = State::Searching;
    CHECK(b.press("Join"));
    CHECK_EQ(b.heard.all(), std::string("stop"));
    b.facts.state = State::Idle;
    asked("Join all the same");
    CHECK(b.press("Join all the same") && b.heard.all() == "join 10.0.0.8");
    b.press("Options");
    b.model.press(b.look().rows[4].button.command);
    asked("Turn it on");
    CHECK(b.press("Back") && b.model.page() == Page::Options && b.heard.calls.empty());
    b.model.press(b.look().rows[4].button.command);
    CHECK(b.press("Turn it on") && b.model.page() == Page::Options && b.heard.all() == "mod on");
    // It is over while he thinks about it.
    b.press("Back");
    b.press("Host");
    b.facts.attempt = false;
    CHECK(b.look().title == "Not connected" && b.model.page() == Page::Main);
    CHECK(b.press("Host") && b.heard.all() == "host");
    // His game opens, or somebody lets him in, before he has answered: it is spoilt already.
    for (const State s : {State::Hosting, State::Connected}) {
        b.facts.attempt = true;
        CHECK(b.press("Host") && b.model.page() == Page::AskSpoil);
        b.play_with(s, 0);
        b.look();
        CHECK(b.model.page() == Page::Main && b.heard.calls.empty());
        b.facts.state = State::Idle;
        b.facts.players.clear();
    }
    // A run of his own that would have counted: that it ends is the greater loss, and one question is enough.
    b.facts.attempt = b.facts.own_run = true;
    CHECK(b.press("Join") && b.look().title == "Give up your own run?" && in_one_line(b.look().info) == "It ends when you join, and no score of it counts.");
    check_fits(b.look(), "a run that counts");
    CHECK(b.press("Join") && b.heard.all() == "join 10.0.0.7");
    // Nobody can come at this moment: then there is nothing to ask.
    b.facts.own_run = false;
    b.facts.why_not = "The game is still loading.";
    CHECK(b.press("Host") && b.look().title == "The game is still loading." && b.heard.calls.empty());
}

/// Whether the mod does anything while he plays alone. The words say whether it is off now or from the next scene on.
TEST(Panel_TheModWhenAlone) {
    Bench b;
    b.model.toggle();
    b.press("Options");
    const auto row = [&] { return b.look().rows[4]; };
    const auto words = [&] {
        std::string all = b.look().info;
        std::replace(all.begin(), all.end(), '\n', ' ');
        return all;
    };
    CHECK(row().name == "Mod when alone" && row().button.label == "On" && b.look().info.empty());
    b.model.press(row().button.command);
    CHECK_EQ(b.heard.all(), std::string("mod off"));
    b.facts.alone = Facts::Alone::Off;
    CHECK(row().button.label == "Off" && words() == "While you are alone this is the game as the store sells it.");
    b.facts.alone = Facts::Alone::Later;
    CHECK(row().button.label == "Off" && words() == "From the next scene on the mod is off while you are alone.");
    b.model.press(row().button.command);
    CHECK_EQ(b.heard.all(), std::string("mod on"));
    // Two lines of words, and something that is off: both can be read. When more is off that goes before the words, for the page has an end.
    for (const size_t off : {1, 6}) {
        b.facts.stopped.assign(off, {"local player", "not possible", false});
        check_fits(b.look(), "options, off from the next scene on");
        check_places(b.look(), "options, off from the next scene on");
        CHECK_EQ(b.look().rows.size(), size_t(off == 1 ? 8 : 9));
        CHECK_EQ(b.look().info.empty(), off == 6);
        CHECK_EQ(b.look().background, std::string(off == 1 ? "" : "and 4 more switched off"));
    }
}

/// The mod does not fit the game, so it sleeps whenever he is alone: a button would do nothing.
TEST(Panel_NothingToChooseWhereTheModDoesNotFit) {
    Bench b;
    b.model.toggle();
    b.press("Options");
    const Command from_before = b.look().rows[4].button.command;
    b.facts.alone = Facts::Alone::Never;
    b.facts.attempt = true;
    const Row row = b.look().rows[4];
    CHECK(row.name == "Mod when alone" && row.detail == "not possible" && row.button.label.empty());
    CHECK(b.look().info.starts_with("While you are alone this is"));
    check_fits(b.look(), "options, another version of the game");
    b.model.press(from_before);
    b.model.press({What::ModAlone, 1, {}});
    CHECK(b.look().title == "Options" && b.heard.calls.empty());
}

/// His settings cannot be written: he reads it at every switch, and it counts until the game ends.
TEST(Panel_WhatCannotBeKeptIsSaid) {
    Bench b;
    b.model.toggle();
    b.press("Options");
    b.facts.attempt = true;
    b.facts.alone = Facts::Alone::Off;
    for (const bool kept : {true, false}) {
        b.heard.can_be_kept = kept;
        for (size_t i = 1; i <= 6; i++) {
            b.press("Back"), b.press("Options");
            CHECK_EQ(b.look().title, std::string("Options"));
            b.model.press(b.look().rows[i].button.command);
            if (i == 4) CHECK(b.press("Turn it on"));
            std::string title = b.look().title;
            std::replace(title.begin(), title.end(), '\n', ' ');
            CHECK_MSG(title == (kept ? "Options" : "This cannot be saved. It counts until the game ends.") && b.model.page() == Page::Options, "%zu: %s", i, title.c_str());
            check_fits(b.look(), "what cannot be kept");
        }
    }
}

/// The page of options in every state, with every length that its lines can have and everything off that can be: the seven rows are there with
/// their buttons, and nothing of them is cut.
TEST(Panel_OptionsWithEverything) {
    using R = run::Respawns;
    using Alone = Facts::Alone;
    for (int state = 0; state <= int(State::Reconnecting); state++)
        for (const Alone alone : {Alone::On, Alone::Off, Alone::Later, Alone::Never})
            for (int rules = 0; rules < 18; rules++)
                for (const int off : {0, 1, 2, 3, 9})
                    for (const int crashed : {0, 1, 5})
                        for (const bool kept : {true, false}) {
                            Bench b;
                            b.facts.state = State(state);
                            b.facts.alone = alone;
                            b.facts.rules = {rules % 2 == 0, R(rules / 2 % 3), R(rules / 6)};
                            b.facts.my_name = "WWWWWWWWWWWWWWWWWWWWWWWW";
                            b.facts.stopped.assign(size_t(off), {"local player", "not possible", false});
                            if (off > 1) b.facts.stopped[1] = {"local player", "by you", true};
                            b.facts.crashed.assign(size_t(crashed), "local player");
                            b.heard.can_be_kept = kept;
                            b.model.toggle();
                            b.press("Options");
                            b.model.press(b.look().rows[5].button.command);  // and the answer to that is three lines long
                            const View& v = b.look();
                            check_fits(v, "options with everything");
                            REQUIRE(v.rows.size() >= 7);
                            CHECK(v.title.find("…") == v.title.npos && v.info.find("…") == v.info.npos);
                            // The words about "Mod when alone" are there as a whole, or give way to what is off and to an answer.
                            CHECK(alone == Alone::On ? v.info.empty() : lines_of(v.info) == 2 || (v.info.empty() && (off + crashed > 0 || !kept)));
                            CHECK_MSG(!kept || off == 0 || v.rows[7].name == "local player", "there is no way to turn it on again");
                            CHECK_MSG(off == 0 || v.rows.size() > 7 || !v.background.empty(), "%d are off, and nobody says so", off);
                            for (size_t i = 1; i < v.rows.size(); i++) CHECK_MSG((v.rows[i].name + v.rows[i].detail).find("…") == std::string::npos, "cut: %s %s", v.rows[i].name.c_str(), v.rows[i].detail.c_str());
                        }
}

/// Goes from every state through every button that is ever shown, several pages deep.
TEST(Panel_EveryButtonInEveryState) {
    int pressed = 0;
    std::set<int> pages, kinds;
    for_all_facts([&](const Facts& facts, const char* where) {
        std::function<void(std::vector<Command>)> walk = [&](std::vector<Command> way) {
            Bench b;
            b.facts = facts;
            b.model.toggle();
            b.look();
            for (const Command& c : way) {
                b.model.press(c);
                b.look();
            }
            CHECK(b.look().open);
            pages.insert(int(b.model.page()));
            check_fits(b.look(), where);
            check_places(b.look(), where);
            // With names of an ordinary length every sentence can be read to its end.
            const std::string words = b.look().title + b.look().info;
            CHECK_MSG(std::string_view(where).find(',') != std::string_view::npos || words.find("…") == std::string::npos, "%s: %s", where, words.c_str());
            if (way.size() >= 3) return;
            for (const Button& next : buttons_of(b.look())) {
                CHECK_MSG(next.command.what != What::None && !next.label.empty(), "%s: a dead button", where);
                kinds.insert(int(next.command.what));
                pressed++;
                if (next.command.what == What::Key && next.command.number % 5 != 0) continue;
                if (next.command.what == What::Letter && next.command.text != " " && next.command.text != "W" && next.command.text != "w") continue;
                std::vector<Command> further = way;
                further.push_back(next.command);
                walk(further);
            }
        };
        walk({});
    });
    CHECK_MSG(pages.size() == 12, "%d pages", int(pages.size()));
    CHECK_MSG(kinds.size() == size_t(What::Forget), "%d kinds of buttons", int(kinds.size()));
    CHECK_MSG(pressed > 1000, "%d", pressed);
}

/// A press can arrive when everything has changed since the picture was drawn.
TEST(Panel_OldPressesDoNoHarm) {
    std::vector<Command> commands;
    for (int what = 0; what <= int(What::Tick); what++)
        for (const int number : {0, 1, Command::kAllTheSame, 3, 200}) commands.push_back({What(what), number, "10.0.0.9"});
    for_all_facts([&](const Facts& facts, const char* where) {
        for (const Command& c : commands) {
            Bench b;
            b.facts = facts;
            b.model.toggle();
            b.look();
            b.heard.calls.clear();
            b.model.press(c);
            check_fits(b.look(), where);
            const State s = facts.state;
            for (const std::string& call : b.heard.calls) {
                const bool fits = call == "host" || call.starts_with("join") || call == "search" ? (s == State::Idle || s == State::Searching) && facts.why_not.empty()
                                  : call == "leave"         ? s != State::Idle && s != State::Searching && s != State::Leaving
                                  : call.starts_with("kick") ? s == State::Hosting
                                  : call.starts_with("fire") ? s != State::Connected && s != State::Leaving
                                  : call.starts_with("wait") ? facts.run.there && !facts.run.mine
                                  : call == "go on" || call == "forget" ? false  // each has a page of its own before it
                                                             : true;
                CHECK_MSG(fits, "%s: %s", where, call.c_str());
            }
        }
    });
}

/// Somebody presses whatever he sees, now and then two things at once, while everything changes under him. It always has room and is no
/// command, and what comes of it makes sense. More of it: --seeds 2000
TEST(Panel_AnyPressAtAnyTime) {
#if defined(_DEBUG)
    constexpr const char* usual = "4";
#else
    constexpr const char* usual = "100";
#endif
    const char* const names[] = {"Nora", "", kLongName, kCommand, "Işıl Çağrı", "你好", "محمد علي", "Дмитрий", "สมชาย", "प्रिया", "👨\u200D👩\u200D👧", "Captain Meriwether Lewis the 2nd"};
    std::set<int> pages;
    int renamed = 0, joined = 0;
    const u64 seeds = u64(std::atoi(testing::option("seeds", usual)));
    for (u64 seed = 1; seed <= seeds; seed++) {
        net::Random random(seed);
        const auto name = [&] { return std::string(names[random.below(int(std::size(names)))]); };
        Bench b;
        for (int step = 0; step < 300; step++) {
            Facts& f = b.facts;
            if (random.chance(0.05)) {
                const State s = State(random.below(int(State::Reconnecting) + 1));
                f.players.clear();
                if (s == State::Hosting || s == State::Connected || s == State::Leaving) b.play_with(s, random.below(4));
                f.state = s;
                for (Facts::Player& p : f.players) p.name = net::clean_name(name());
                f.own_run = random.chance(0.3);
                f.why_not = random.chance(0.2) ? "Finish the introduction of the game first: hosting and joining work after it." : "";
                f.problem = random.chance(0.4) ? "The host has another build of mod 10.20.30-beta-4, or other game content." : "";
                f.recent.clear();
                for (int i = random.below(7); i > 0; i--) f.recent.push_back({name(), "10.0.0." + std::to_string(i)});
                f.games.assign(size_t(random.below(9)), {net::clean_name(name()), "10.0.0.9", 2, 4, true, true});
                f.stopped.assign(size_t(random.below(9)), {"enemies", "crash", true});
                f.run = {random.chance(0.6), random.chance(0.3), name(), random.chance(0.5) ? "Habs" : "", 1 + random.below(4), random.chance(0.8), Back(1 + random.below(8)), random.between(0, 5)};
                b.heard.stays_because = random.chance(0.3) ? "Your game lacks something. You both need the same version. (Level_Warehouse)" : "";
                f.my_addresses = {net::ipv4(192, 168, 1, 34), net::ipv4(100, 101, 102, 103)};
                f.my_name = net::clean_name(name());
                f.has_a_name = random.chance(0.7);
                f.last_host = random.chance(0.5) ? "10.0.0.5" : "";
                f.streamer = random.chance(0.4);
                b.heard.can_be_kept = random.chance(0.8);
            }
            if (!b.model.open()) b.model.toggle();
            const View v = b.look();
            const std::string where = "seed " + std::to_string(seed) + ", step " + std::to_string(step);
            check_fits(v, where.c_str());
            check_places(v, where.c_str());
            pages.insert(int(b.model.page()));
            const std::vector<Button> all = buttons_of(v);
            const auto any = [&] { return all[size_t(random.below(int(all.size())))].command; };
            Command c = any();
            for (const Button& way : all)  // or he would hardly ever get to the page with the name
                if ((way.command.what == What::OpenOptions || way.command.what == What::OpenName) && random.chance(0.2)) c = way.command;
            // Two hands in the same frame: the second one still sees what was there before the first.
            if (random.chance(0.1)) b.model.press(any());
            b.heard.calls.clear();
            b.model.press(c);
            for (const std::string& call : b.heard.calls) {
                if (call.starts_with("rename ")) {
                    const std::string to = call.substr(7);
                    CHECK_MSG(c.what == What::SaveName && !to.empty() && to == net::clean_name(to, ""), "%s: %s", where.c_str(), call.c_str());
                    renamed++;
                } else if (call.starts_with("join ")) {
                    CHECK_MSG(net::parse_endpoint(call.substr(5)).has_value() && (f.state == State::Idle || f.state == State::Searching) && f.why_not.empty(), "%s: %s", where.c_str(), call.c_str());
                    joined++;
                }
            }
        }
    }
    CHECK_MSG((pages.size() == 11 && renamed > 10 && joined > 10) || seeds < 100, "%d pages, %d new names, joined %d times", int(pages.size()), renamed, joined);
}

// ---- others see what he sees

namespace {
/// All that can be read on this page.
std::string read(const View& v) {
    std::string all;
    for (const Piece& p : lay_out(v).pieces) all += p.text + "\n";
    return all;
}
/// Something of an address: a number, a dot, a number.
bool has_an_address(const std::string& text) {
    for (size_t at = 1; at + 1 < text.size(); at++)
        if (text[at] == '.' && std::isdigit(u8(text[at - 1])) && std::isdigit(u8(text[at + 1]))) return true;
    return false;
}
}  // namespace

/// Every page in every state, three presses deep: there is no address on it unless he has asked for it.
TEST(Streamer_NoAddressIsToBeRead) {
    int pages = 0, open = 0;
    for_all_facts([&](const Facts& facts, const char* where) {
        std::function<void(std::vector<Command>)> walk = [&](std::vector<Command> way) {
            Bench b;
            b.facts = facts;
            b.model.toggle();
            b.look();
            for (const Command& c : way) b.model.press(c), b.look();
            pages++;
            if (!facts.streamer) open += has_an_address(read(b.look()));
            else CHECK_MSG(!has_an_address(read(b.look())), "%s: %s", where, read(b.look()).c_str());
            if (way.size() >= 3) return;
            for (const Button& next : buttons_of(b.look())) {
                if (next.command.what == What::Show || next.command.what == What::Letter || (next.command.what == What::Key && next.command.number % 5 != 0)) continue;
                std::vector<Command> further = way;
                further.push_back(next.command);
                walk(further);
            }
        };
        walk({});
    });
    CHECK_MSG(pages > 1000 && open > 100, "%d pages, %d of them with an address when nothing is hidden", pages, open);
}

/// The shortest address and the longest look the same, also in where everything stands.
TEST(Streamer_NothingCanBeCounted) {
    std::vector<std::string> first, address, typing;
    for (const bool longest : {false, true}) {
        Bench b;
        b.facts.streamer = true;
        b.facts.my_addresses = longest ? std::vector<u32>{net::ipv4(192, 168, 100, 200), net::ipv4(100, 101, 102, 103)} : std::vector<u32>{net::ipv4(10, 0, 0, 1), net::ipv4(100, 64, 0, 1)};
        b.facts.my_port = longest ? 65000 : net::kDefaultPort;
        b.facts.last_host = longest ? "192.168.100.200:6500" : "1.1.1.1";  // (there is room for one sign more)
        for (const char* name : {"Ada", "", "Bob", "Bob"}) b.facts.recent.push_back({name, b.facts.last_host});
        b.model.toggle();
        std::string places;
        for (const Piece& p : lay_out(b.look()).pieces) places += testing::format("%s %.2f %.2f %.2f %.2f %.2f\n", p.text.c_str(), p.box.x, p.box.y, p.box.width, p.box.height, p.font);
        first.push_back(places);
        b.press("Join by address");
        address.push_back(read(b.look()));
        b.type("7");  // one dot for each key, whatever stands before them
        CHECK_EQ(b.look().entry, std::string("•••••••••_"));
        b.press("Del");
        CHECK_EQ(b.look().entry, std::string("••••••••_"));
        // What he cannot read he cannot correct: it goes as a whole. With one key for each sign of it the keys could be counted.
        b.press("Del");
        CHECK_EQ(b.look().entry, std::string("_"));
        b.press("Del");
        b.type(longest ? "10.0" : "9:99");
        typing.push_back(read(b.look()));
        CHECK_EQ(b.look().entry, std::string("••••_"));
        // He reads it and corrects its end: what is left of it is hidden as before, and stays what it was.
        b.press("Back"), b.press("Join by address"), b.press("Show");
        const std::string before = b.look().entry;
        b.press("Del"), b.press("Del"), b.press("5"), b.press("Hide");
        CHECK_EQ(b.look().entry, std::string("•••••••••_"));
        b.press("Del"), b.press("6"), b.press("Show");
        CHECK_EQ(b.look().entry, before.substr(0, before.size() - 3) + "6_");
    }
    CHECK_EQ(first[0], first[1]);
    CHECK_EQ(address[0], address[1]);
    CHECK_EQ(typing[0], typing[1]);
    CHECK(first[0].find("••••••••") != std::string::npos && address[0].find("••••••••_") != std::string::npos);
}

TEST(Streamer_ShowsForTenSeconds) {
    Bench b;
    b.facts.streamer = true;
    b.facts.my_addresses = {net::ipv4(192, 168, 1, 34), net::ipv4(100, 101, 102, 103)};
    b.facts.recent = {{"Ada", "100.64.1.2"}};
    b.facts.last_host = "100.64.1.2";
    b.model.toggle();
    CHECK(b.look().hidden.size() == 2 && b.look().hidden[0].name == "Wi-Fi" && b.look().hidden[1].name == "Tailscale" && b.look().info.empty());
    CHECK_EQ(b.rows(), std::string("Ada (••••••••)"));
    REQUIRE(b.press("Show"));
    const double since = b.now;
    CHECK(b.look().hidden[0].name == "Wi-Fi" && b.look().hidden[0].detail == "192.168.1.34" && b.look().hidden[1].name == "VPN" && b.look().hidden[1].detail == "100.101.102.103" && b.rows() == "Ada (100.64.1.2)" && b.look().hidden[0].button.label == "Hide");
    b.now = since + 9.9;
    CHECK_EQ(b.look().hidden[0].detail, std::string("192.168.1.34"));
    b.now = since + 10.1;
    CHECK(!has_an_address(read(b.look())) && b.look().hidden[0].button.label == "Show");
    // He can hide it himself, and another page does.
    for (const char* hides : {"Hide", "Options"}) {
        CHECK(b.press("Show") && has_an_address(read(b.look())));
        CHECK(b.press(hides) && !has_an_address(read(b.look())));
        if (b.model.page() == Page::Options) b.press("Back");
        CHECK(!has_an_address(read(b.look())));
    }
    // What is being typed has its own.
    REQUIRE(b.press("Join by address"));
    CHECK_EQ(b.look().entry, std::string("••••••••_"));
    CHECK(b.press("Show") && b.look().entry == "100.64.1.2_");
    b.press("Del"), b.press("3");
    CHECK_EQ(b.look().entry, std::string("100.64.1.3_"));
    b.now += 10.1;
    CHECK_EQ(b.look().entry, std::string("•••••••••_"));
    // The wrist menu is shut for a moment, and the panel in it waits: the time goes on.
    CHECK(b.press("Show") && !b.model.waits(true, b.now));
    CHECK(b.model.waits(false, b.now) && b.model.waits(false, b.now + 9) && has_an_address(read(b.model.view())));
    // When it is over it is drawn once more in the shut menu: that comes up as it was, and is looked at only in the next frame.
    b.now += 10.1;
    CHECK(!b.model.waits(false, b.now));
    CHECK_EQ(b.look().entry, std::string("•••••••••_"));
    CHECK(b.model.waits(false, b.now + 0.1) && b.model.waits(false, b.now + 30));
}

/// A full first page: what gives way is what gives way without it, and before the addresses go the words about what is off.
TEST(Streamer_WhatGivesWayOnAFullPage) {
    int pages = 0, without_words = 0;
    for (int n = 0; n < 2 * 4 * 32; n++) {
        const State s = n & 1 ? State::Hosting : State::Idle;
        const int others = (n >> 1) & 3;
        const bool off = n & 8, run = n & 16, doing = n & 32, offline = n & 64, problem = n & 128;
        if (s == State::Idle ? others || offline : problem) continue;
        View both[2];
        for (const bool streamer : {false, true}) {
            Bench b;
            if (s == State::Hosting) b.play_with(s, others);
            b.facts.state = s;
            b.facts.streamer = streamer;
            b.facts.my_addresses = {net::ipv4(192, 168, 1, 34), net::ipv4(100, 101, 102, 103)};
            if (off) b.facts.stopped = {{"bodies", "by you", true}, {"sound", "by you", true}};
            if (run) b.facts.run = {.there = true, .mine = true, .with = "Ben", .place = "Habs", .players = 2, .can_go_on = true, .step = Back(1), .seconds = 0};
            if (doing) b.facts.doing = "Waiting for Ben to come out of the level that is being built";
            b.facts.offline = offline;
            if (problem) b.facts.problem = "The connection to the host is lost.";
            b.model.toggle();
            both[streamer] = b.look();
            check_fits(b.look(), "a full page");
            check_places(b.look(), "a full page");
        }
        pages++;
        const auto has = [&](const char* address) { return both[0].info.find(address) != std::string::npos; };
        CHECK_MSG(both[1].hidden.size() == size_t(has("192.168.1.34")) + size_t(has("100.101.102.103")), "%d: it hides %d of\n%s", n, int(both[1].hidden.size()), read(both[0]).c_str());
        const bool said = both[0].info.find("Off: ") != std::string::npos, says = both[1].info.find("Off: ") != std::string::npos;
        without_words += said && !says;
    }
    CHECK_MSG(pages >= 80 && without_words < pages / 4, "%d pages, the words about what is off have no room on %d", pages, without_words);
}

/// Where dots stand there is a button that shows what is behind them, also when this machine has no address of its own.
TEST(Streamer_WhereThereAreDotsThereIsShow) {
    for (const size_t hosts : {0, 1, 4}) {
        Bench b;
        b.facts.streamer = true;
        for (size_t i = 0; i < hosts; i++) b.facts.recent.push_back({i < 2 ? "Bob" : "", "100.64.1." + std::to_string(2 + i)});
        b.model.toggle();
        CHECK_EQ(b.look().hidden.size(), size_t(hosts > 0));  // with nothing to show there is nothing to press
        CHECK(b.look().rows.size() == hosts || (hosts == 4 && b.look().rows.size() >= 2));  // as many as there is room for
        check_fits(b.look(), "no address of my own");
        check_places(b.look(), "no address of my own");
        if (hosts == 0) continue;
        CHECK(b.press("Show"));
        CHECK_MSG(has_an_address(read(b.look())), "%s", read(b.look()).c_str());
        CHECK(b.look().hidden.size() == 1 && b.press("Hide") && !has_an_address(read(b.look())));
    }
    // Every page, in every state.
    for_all_facts([&](const Facts& facts, const char* where) {
        Bench b;
        b.facts = facts;
        b.model.toggle();
        for (const char* page : {"", "Join by address"}) {
            if (*page && !b.press(page)) continue;
            const auto all = buttons_of(b.look());
            const bool dots = read(b.look()).find("•") != std::string::npos;
            CHECK_MSG(!dots || std::any_of(all.begin(), all.end(), [](const Button& one) { return one.label == "Show"; }), "%s: %s", where, read(b.look()).c_str());
        }
    });
}

/// Everything else is as before: the buttons know the address, and what was typed is what was typed.
TEST(Streamer_HidesAndDoesNothingElse) {
    Bench b;
    b.facts.recent = {{"Ada", "100.64.1.2:48000"}};
    b.facts.my_addresses = {net::ipv4(192, 168, 1, 34)};
    b.model.toggle();
    CHECK(b.look().hidden.empty() && has_an_address(read(b.look())));
    b.press("Options");
    const auto row = [&] { return b.look().rows[6]; };
    CHECK(row().name == "Streamer mode" && row().button.label == "Off");
    b.model.press(row().button.command);
    CHECK_EQ(b.heard.all(), std::string("streamer on"));
    b.facts.streamer = true;
    CHECK_EQ(row().button.label, std::string("On"));
    b.press("Back");
    CHECK(b.press("Join") && b.heard.all() == "join 100.64.1.2:48000");
    b.facts.state = State::Connecting;
    b.facts.target = "100.64.1.2:48000";
    CHECK_EQ(b.look().title, std::string("Asking the host"));
    b.facts.state = State::Idle;
    b.press("Join by address");
    b.type("192.168.1.20");
    CHECK(b.press("Join") && b.heard.all() == "join 192.168.1.20");
    b.press("Options");
    b.model.press(row().button.command);
    CHECK_EQ(b.heard.all(), std::string("streamer off"));
}

// ---- my name

/// For players everywhere: the English alphabet in its order, the digits, and the signs that people put into such names.
TEST(Name_TheKeys) {
    std::string small, capital;
    for (const Letter& l : kLetters) small += l.small, capital += l.capital;
    CHECK_EQ(small, std::string("abcdefghijklmnopqrstuvwxyz1234567890-_."));
    CHECK_EQ(capital, std::string("ABCDEFGHIJKLMNOPQRSTUVWXYZ1234567890-_."));

    Bench b;
    b.model.toggle();
    b.press("Options");
    b.press("Change");
    const Layout l = lay_out(b.look());
    int keys = 0;
    for (const Piece& p : l.pieces) {
        if (p.command.what != What::Letter && p.command.what != What::Key) continue;
        keys++;
        CHECK_MSG(p.box.width >= 7.6f && p.box.height >= 6.3f, "%s: %.2f x %.2f", p.text.c_str(), p.box.width, p.box.height);
        if (p.text != "Space" && p.command.what == What::Letter) CHECK_EQ(p.text, p.command.text);  // it writes what stands on it
    }
    CHECK_EQ(keys, kKeysOfAName);
    CHECK_EQ(keys, 42);
    CHECK_MSG(std::fabs(l.height - 101.52f) < 0.1f, "the page has another size: %.2f", l.height);
    // Each of them, as a capital and then as a small one.
    for (const Letter& letter : kLetters) {
        CHECK(b.look().capitals && b.press(letter.capital) && !b.look().capitals && b.press(letter.small));
        CHECK(net::same_letters(letter.capital, letter.small));
        CHECK_EQ(b.look().entry, std::string(letter.capital) + letter.small + "_");
        CHECK(b.press("Del") && b.press("Del") && b.look().entry == "_");
    }
}

TEST(Name_BeginsWithTheOneThatHeHas) {
    Bench b;
    b.facts.my_name = "Player 57";
    b.model.toggle();
    b.press("Options");
    CHECK_EQ(b.look().rows[0].detail, std::string("Player 57"));
    b.press("Change");
    CHECK(b.model.page() == Page::Name && b.look().title == "Your name" && b.look().entry == "_" && b.labels() == "Save, Back");  // that is no name
    b.press("Back");
    CHECK(b.model.page() == Page::Options);
    b.facts.my_name = "Noraa";
    b.facts.has_a_name = true;
    b.press("Change");
    CHECK_EQ(b.look().entry, std::string("Noraa_"));
    b.press("Del");  // one letter, and not all of it
    b.press("Save");
    CHECK(b.heard.all() == "rename Nora" && b.model.page() == Page::Options);
    // What he has not saved is forgotten.
    b.press("Change");
    b.type_name("x^");
    b.press("Back");
    b.press("Change");
    CHECK(b.look().entry == "Noraa_" && !b.look().capitals && b.heard.calls.empty());
}

/// A press that was still under way when he had gone to another page does nothing there.
TEST(Name_KeysBelongToTheirPage) {
    Bench b;
    b.facts.my_name = "Ada";
    b.facts.has_a_name = true;
    b.facts.last_host = "10.0.0.7";
    b.model.toggle();
    b.press("Join by address");
    b.model.press({What::Letter, 0, "x"});
    CHECK_EQ(b.look().entry, std::string("10.0.0.7_"));
    b.model.press({What::SaveName, 0, {}});  // his name would be an address
    CHECK(b.model.page() == Page::Address && b.heard.calls.empty());
}

/// What stands on a key is what it writes, whatever was pressed before.
TEST(Name_WhatStandsOnAKeyIsWhatItWrites) {
    Bench b;
    b.model.toggle();
    b.press("Options");
    b.press("Change");
    net::Random random(4);
    std::string typed;
    for (int i = 0; i < 1000; i++) {
        const std::vector<Button> keys = buttons_of(b.look());
        const Button key = keys[size_t(random.below(int(keys.size())))];
        if (key.command.what != What::Letter && key.command.what != What::Key) continue;
        b.model.press(key.command);
        if (key.label == "Del") drop_last(typed);
        else if (key.label != "Shift" && characters_of(typed) < 20) typed += key.label == "Space" ? " " : key.label;
        CHECK_EQ(b.look().entry, fit_end(typed + "_", kRoom, kSmallestEntryFont));
    }
}

TEST(Name_CapitalsComeByThemselves) {
    Bench b;
    b.model.toggle();
    b.press("Options");
    b.press("Change");
    b.type_name("ivy o.k. x-ray_7");
    CHECK_EQ(b.look().entry, std::string("Ivy O.k. X-ray_7_"));  // a word begins behind a blank
    for (int i = 0; i < 16; i++) b.press("Del");
    CHECK_EQ(b.look().entry, std::string("_"));
    b.type_name("^ad^a^^m 2^b");  // shift: the other way round, for one letter; twice is not at all
    CHECK_EQ(b.look().entry, std::string("adAm 2B_"));
    b.type_name("^");
    CHECK(b.look().capitals);
    b.type_name(" ");
    CHECK(b.look().capitals);  // it is over with the next sign, whatever that is
    b.type_name("x");
    CHECK_EQ(b.look().entry, std::string("adAm 2B X_"));
}

TEST(Name_TwentyCharacters) {
    Bench b;
    b.model.toggle();
    b.press("Options");
    b.press("Change");
    for (int i = 0; i < 25; i++) b.type_name("q");
    CHECK_EQ(b.look().entry, "Q" + std::string(19, 'q') + "_");
    // They are counted as signs and not as bytes.
    b.press("Back");
    b.facts.my_name = "Дмитрий";
    b.facts.has_a_name = true;
    b.press("Change");
    for (int i = 0; i < 25; i++) b.type_name("q");
    b.press("Save");
    CHECK_EQ(b.heard.all(), "rename Дмитрий" + std::string(13, 'q'));
    b.press("Change");
    // One from the settings may be longer. It stays until he changes it, and then letters can only go.
    b.press("Back");
    b.facts.my_name = "Captain Meriwether Lewis the 2nd";
    b.facts.has_a_name = true;
    b.press("Change");
    b.type_name("x");
    CHECK(b.look().entry.ends_with("Lewis the 2nd_"));
    b.press("Save");
    CHECK_EQ(b.heard.all(), std::string("rename Captain Meriwether Lewis the 2nd"));
    b.press("Change");
    for (int i = 0; i < 13; i++) b.press("Del");
    b.type_name("xy");
    b.press("Save");
    CHECK_EQ(b.heard.all(), std::string("rename Captain Meriwether X"));
}

/// Names that people give themselves, in their own letters. They come out of the installer or out of coop.cfg.
constexpr const char* kFromEverywhere[] = {
    "Zoë Müller", "Łukasz Żółć", "Işıl Çağrı", "Nguyễn Thị Ánh", "Þórður", "Дмитрий Ёж", "Ελένη Σταύρου", "محمد علي", "דניאל כהן", "佐藤 さくら", "김민준", "สมชาย ใจดี", "प्रिया शर्मा", "Ada 🎯🇧🇷", "علی\u200Cرضا", "Ada 👩🏽\u200D🚀",
};

/// His name has the shapes that everybody else sees, also while he makes another one of it: for as long as one of its Chinese signs is left.
TEST(Name_InItsShapes) {
    using letters::Shapes;
    Bench b;
    b.facts.my_name = "田中直樹";
    b.facts.my_shapes = Shapes::Japan;
    b.facts.has_a_name = true;
    b.model.toggle();
    b.press("Options");
    CHECK_EQ(b.look().rows[0].detail, letters::alone("田中直樹", Shapes::Japan));
    b.press("Change");
    CHECK_EQ(b.look().entry, letters::alone("田中直樹_", Shapes::Japan));
    b.press("Space");  // a blank at its end is no other name
    CHECK_EQ(b.look().entry, letters::alone("田中直樹 _", Shapes::Japan));
    b.type_name("x");
    CHECK_EQ(b.look().entry, letters::alone("田中直樹 X_", Shapes::Japan));
    b.press("Del"), b.press("Del"), b.press("Del");
    CHECK_EQ(b.look().entry, letters::alone("田中直_", Shapes::Japan));
    for (int i = 0; i < 3; i++) b.press("Del");
    CHECK_EQ(b.look().entry, std::string("_"));
}

/// He sees his name as it is, and nothing of it is lost by opening the page, by adding a letter, or by saving it untouched.
TEST(Name_OfAnyLanguageStays) {
    for (const std::string name : kFromEverywhere) {
        CHECK_EQ(net::clean_name(name), name);
        Bench b;
        b.facts.my_name = name;
        b.facts.has_a_name = true;
        b.model.toggle();
        b.press("Options");
        std::string there = b.look().rows[0].detail;
        for (const char* part : {"\u2068", "\u2069", "…"})  // what sets it apart is not part of it, and it can be cut
            if (const size_t at = there.find(part); at != there.npos) there.erase(at, 3);
        CHECK_MSG(there.size() > 3 && name.starts_with(there), "the options say %s for %s", b.look().rows[0].detail.c_str(), name.c_str());
        b.press("Change");
        CHECK_MSG(b.look().entry == fit_end(plain(name + "_"), kRoom, kSmallestEntryFont), "%s is shown as %s", name.c_str(), b.look().entry.c_str());
        b.press("Save");
        CHECK_EQ(b.heard.all(), "rename " + name);
        b.press("Change");
        b.type_name(" x");
        b.press("Save");
        CHECK_EQ(b.heard.all(), "rename " + name + " X");
        // Every press on "Del" takes one sign away, whole, until nothing is left.
        b.press("Change");
        std::string left = name;
        int presses = 0;
        for (; !left.empty() && presses < 40; presses++) {
            b.press("Del");
            drop_last(left);
            CHECK_MSG(name.starts_with(left) && net::clean_name(left + "_") == left + "_", "half a sign is left of %s: %s", name.c_str(), left.c_str());
            CHECK_EQ(b.look().entry, fit_end(plain(left + "_"), kRoom, kSmallestEntryFont));
        }
        CHECK_MSG(b.look().entry == "_" && presses <= characters_of(name), "%s: %d presses", name.c_str(), presses);
    }
}

TEST(Name_NothingIsNone) {
    Bench b;
    b.model.toggle();
    b.press("Options");
    b.press("Change");
    const Layout before = lay_out(b.look());
    for (const char* nothing : {"", " ", "  "}) {
        b.type_name(nothing);
        b.press("Save");
        CHECK_EQ(b.look().title, std::string("A name needs at least one\nletter."));
        CHECK(b.heard.calls.empty() && b.model.page() == Page::Name);
        // The keys stand where they stood, or the next press would meet another one.
        const Layout with_answer = lay_out(b.look());
        CHECK(with_answer.height == before.height && with_answer.pieces[0].box.y == before.pieces[0].box.y);
        for (size_t i = 1; i < before.pieces.size(); i++) CHECK(with_answer.pieces[i].box == before.pieces[i].box);
    }
    b.type_name("  ada  ");
    CHECK_EQ(b.look().title, std::string("Your name"));  // typing takes the answer away
    b.press("Save");
    CHECK_EQ(b.heard.all(), std::string("rename Ada"));  // without blanks at its ends

    b.heard.can_be_kept = false;
    b.press("Change");
    b.type_name("ada");
    b.press("Save");
    CHECK(b.model.page() == Page::Options && b.look().title == "Your name cannot be\nsaved. It counts until the\ngame ends." && b.heard.all() == "rename Ada");
    check_fits(b.look(), "not saved");
}

/// However many and however wide: it stays in its line, and what he types now is in sight.
TEST(Name_WideOnesFit) {
    for (const std::string letter : {"w", "i", "s", "m", "-", "."}) {
        Bench b;
        b.model.toggle();
        b.press("Options");
        b.press("Change");
        for (int i = 0; i < 20; i++) {
            b.press("Shift");
            if (!b.look().capitals) b.press("Shift");
            b.type_name(letter);
            check_fits(b.look(), letter.c_str());
            check_places(b.look(), letter.c_str());
        }
        CHECK_MSG(b.look().entry.starts_with("…") == (letter == "w" || letter == "m"), "%s", b.look().entry.c_str());
    }
}

// ---- the hosts from before

TEST(Recent_OnePressAndOnMyWay) {
    Bench b;
    b.model.toggle();
    CHECK(b.look().heading.empty() && b.look().rows.empty());  // nobody yet
    b.facts.recent = {{"Nora", "100.101.102.103"}, {"Bob", "10.0.0.7:48000"}};
    CHECK_EQ(b.labels(), std::string("Host, Join by address, Search, Join, Join, Options"));
    CHECK(b.look().heading == "Recent" && b.rows() == "Nora () / Bob (10.0.0.7:48000)");  // the address where it has room
    b.press("Join");
    CHECK_EQ(b.heard.all(), std::string("join 100.101.102.103"));
    b.facts.own_run = true;  // he is asked, as when he has found a game
    b.press("Join");
    CHECK(b.heard.calls.empty() && b.look().title == "Give up your own run?");
    b.press("Join");
    CHECK_EQ(b.heard.all(), std::string("join 100.101.102.103"));
    b.facts.why_not = "Wait until the scene is loaded.";
    b.press("Join");
    CHECK(b.heard.calls.empty() && b.look().title == "Wait until the scene is\nloaded.");
    // Only while there is no game.
    for (const State s : {State::Starting, State::Connecting, State::Reconnecting, State::Leaving}) {
        b.facts.state = s;
        CHECK(b.look().heading != "Recent" && b.look().rows.empty());
    }
    b.play_with(State::Hosting, 1);
    CHECK_EQ(b.rows(), std::string("Hanna (host, you) / Ayse (40 ms)"));
}

/// As many as there is room for, four at most. What stands above them stays, line for line.
TEST(Recent_AsManyAsFit) {
    std::set<size_t> seen;
    for (const char* problem : {"", "Nobody answers at that address.", "The host has version 200522 of the game, you have 200611."})
        for (int addresses = 0; addresses <= 2; addresses++)
            for (const bool off : {false, true})
                for (size_t known = 0; known <= 6; known++) {
                    Bench b;
                    b.model.toggle();
                    b.facts.problem = problem;
                    if (addresses > 0) b.facts.my_addresses.push_back(net::ipv4(192, 168, 1, 34));
                    if (addresses > 1) b.facts.my_addresses.push_back(net::ipv4(100, 101, 102, 103));
                    if (off) b.facts.stopped = {{"sound", "by you", true}};
                    const View without = b.look();
                    for (size_t i = 0; i < known; i++) b.facts.recent.push_back({"Friend " + std::to_string(i), "100.101.102." + std::to_string(i)});
                    const View& v = b.look();
                    char where[60];
                    std::snprintf(where, sizeof where, "%d lines, %d addresses, off %d, %d known", lines_of(v.title), addresses, int(off), int(known));
                    check_fits(v, where);
                    check_places(v, where);
                    CHECK_MSG(v.title == without.title && v.info == without.info && v.buttons == without.buttons && lines_of(v.info) == std::max(addresses, 1) + int(off), "%s: %s", where, v.info.c_str());
                    CHECK(v.heading.empty() == v.rows.empty() && v.rows.size() <= std::min<size_t>(known, 4));
                    for (size_t i = 0; i < v.rows.size(); i++) CHECK(v.rows[i].name == "Friend " + std::to_string(i) && v.rows[i].button.command.text == b.facts.recent[i].address);
                    // One more would have no room.
                    if (v.rows.size() < std::min<size_t>(known, 4)) CHECK_MSG(height(v) + (v.rows.empty() ? 16.56f : 7) > kPanelHeight, "%s: %d rows, %.1f high", where, int(v.rows.size()), height(v));
                    if (known >= 4) seen.insert(v.rows.size());
                    if (*problem == '\0') CHECK_MSG(v.rows.size() >= std::min<size_t>(known, off && addresses > 1 ? 2 : 3), "%s: only %d", where, int(v.rows.size()));
                }
    std::string all;
    for (const size_t n : seen) all += " " + std::to_string(n);
    std::printf("    of four or more there is room for%s\n", all.c_str());
}

TEST(Recent_NoTwoLookTheSame) {
    Bench b;
    b.model.toggle();
    b.facts.recent = {{"Nora", "100.101.102.103"}, {"Nora", "192.168.1.34"}};
    CHECK_EQ(b.rows(), std::string("Nora (100.101.102.103) / Nora (192.168.1.34)"));
    CHECK(b.look().rows[0].font < kSmallFont && b.look().rows[1].font == kSmallFont);  // to the last digit
    b.facts.recent = {{"Captain Meatball the First", "10.0.0.2"}, {"Captain Meatball the Second", "10.0.0.3"}};
    CHECK_EQ(b.rows(), std::string("Captain Meat… (10.0.0.2) / Captain Meat… (10.0.0.3)"));  // they are alike because they are cut
    // One is from the time before anybody had said whose shapes his signs have, or from another PC.
    using letters::Shapes;
    for (const auto& [one, other] : {std::pair{Shapes::Unsaid, Shapes::China}, {Shapes::Unsaid, Shapes::Japan}, {Shapes::Taiwan, Shapes::HongKong}, {Shapes::Japan, Shapes::Japan}})
        for (const char* name : {"田中田中田中田中", "محمد عبدالرحمن الأحمد 田"}) {
            b.facts.recent = {{letters::alone(name, one), "100.101.102.103"}, {letters::alone(name, other), "192.168.1.34"}};
            CHECK_MSG(b.look().rows[0].detail == "100.101.102.103" && b.look().rows[1].detail == "192.168.1.34", "%s", b.rows().c_str());
        }
    b.facts.recent = {{"", "100.101.102.103"}};  // from the time before names were kept
    CHECK_EQ(b.rows(), std::string("100.101.102.103 ()"));
    b.facts.recent = {{"", "100.101.102.103:48000"}};
    CHECK(b.rows() == "100.101.102.103:48000 ()" && b.look().rows[0].font >= kSmallestFont);
    b.facts.recent = {{"<b>", "10.0.0.1"}};
    CHECK_EQ(b.look().rows[0].name, std::string("‹b>"));

    net::Random random(3);
    const char* const names[] = {"Nora", "Ayse", "", kLongName, "WWWWWWWW MMMMMMMM WWWWWWWW MMMMX", "王小明王小明王小明王小明王小明", "محمد", "Дмитрий Александрович", "I", "100.64.0.1"};
    for (int round = 0; round < 500; round++) {
        b.facts.recent.clear();
        for (u32 i = 0; i < 4; i++) {
            const net::Endpoint at{net::ipv4(100 + u32(random.below(100)), 64 + i, 0, 1), u16(random.chance(0.5) ? net::kDefaultPort : 10000 + random.below(50000))};
            b.facts.recent.push_back({names[random.below(int(std::size(names)))], net::typed_text(at)});
        }
        const View& v = b.look();
        check_fits(v, "random hosts");
        std::set<std::string> different;
        for (const Row& r : v.rows) different.insert(r.name + kRowBlank + r.detail);
        CHECK_MSG(different.size() == v.rows.size(), "round %d: %s", round, b.rows().c_str());
    }
}

/// A run that goes on another day: from the first page to its own, and what a guest can do there.
TEST(Run_OfAGuest) {
    Bench b;
    b.facts.run = {.there = true, .with = "Hanna", .place = "Habs", .players = 3, .step = Back::Looking};
    b.model.toggle();
    CHECK_EQ(b.labels(), std::string("Host, Join by address, Search, Your run, Options"));
    CHECK(b.press("Your run") && b.model.page() == Page::Run);
    CHECK(b.look().title == "Your run with Hanna" && b.look().info == "Next: Habs, for 3\nWaiting for Hanna");
    CHECK_EQ(b.labels(), std::string("Stop waiting, Go on alone, Forget it, Back"));
    CHECK(b.press("Stop waiting"));
    CHECK_EQ(b.heard.all(), std::string("wait no more"));
    b.facts.run.step = Back::Stopped;
    CHECK(b.look().info.ends_with("Nobody takes you along.") && b.labels() == "Wait for Hanna, Go on alone, Forget it, Back");
    CHECK(b.press("Wait for Hanna"));
    CHECK_EQ(b.heard.all(), std::string("wait"));

    // Each of the two has a question before it, and "No" leads back.
    CHECK(b.press("Go on alone") && b.heard.calls.empty() && b.look().title == "Go on without Hanna?");
    CHECK(b.press("No") && b.model.page() == Page::Run && b.press("Forget it"));
    CHECK(b.heard.calls.empty() && b.look().title == "Forget this run?" && b.press("No") && b.model.page() == Page::Run);
    // A press that comes when its question is not there any more does nothing.
    b.model.press({Command::What::Forget, 0, {}});
    b.model.press({Command::What::GoOn, 0, {}});
    CHECK(b.heard.calls.empty() && b.model.page() == Page::Run);
    b.press("Go on alone");
    b.heard.stays_because = "Wait until the scene is loaded.";
    CHECK(b.press("Go on") && b.heard.all() == "go on" && b.model.page() == Page::Main && b.look().title == "Wait until the scene is\nloaded.");
    b.press("Your run");
    b.press("Forget it");
    CHECK(b.press("Forget it") && b.heard.all() == "forget" && b.model.page() == Page::Main);
    b.facts.run = {};
    CHECK_EQ(b.labels(), std::string("Host, Join by address, Search, Options"));

    // There is no going on from here with one that this version cannot read, and the page goes with its run.
    b.facts.run = {.there = true, .with = "Hanna", .can_go_on = false, .step = Back::Elsewhere};
    b.press("Your run");
    CHECK_EQ(b.labels(), std::string("Stop waiting, Forget it, Back"));
    CHECK_EQ(b.look().info, std::string("Hanna is there, but not in this\nrun."));
    b.facts.state = State::Connecting;
    CHECK(b.model.page() == Page::Run && b.look().open && b.model.page() == Page::Main && b.labels() == "Cancel, Options");
}

/// The five seconds: the first thing that he sees when he opens the panel is how to stop it.
TEST(Run_StopInTheLastMoment) {
    Bench b;
    b.facts.run = {.there = true, .with = "Hanna", .step = Back::Soon, .seconds = 3.4};
    b.facts.recent = {{"Hanna", "10.0.0.2"}};
    b.model.toggle();
    CHECK(b.look().title == "You come along in 4 s" && b.labels() == "Stop, Options");
    CHECK(b.press("Stop"));
    CHECK_EQ(b.heard.all(), std::string("wait no more"));
    b.facts.run.step = Back::Stopped;
    CHECK(b.look().title == "Not connected" && b.labels() == "Host, Join by address, Search, Your run, Join, Options");
    b.press("Your run");
    b.facts.run.step = Back::Soon;
    CHECK(b.look().title == "You come along in 4 s" && b.labels() == "Stop, Back");
}

TEST(Run_OfItsHost) {
    Bench b;
    b.facts.run = {.there = true, .mine = true, .with = "Ayse", .place = "Habs", .players = 2};
    b.model.toggle();
    b.press("Your run");
    CHECK(b.look().title == "Your run with Ayse" && b.look().info == "Next: Habs, for 2" && b.labels() == "Go on, Forget it, Back");
    CHECK(b.press("Go on") && b.heard.all() == "go on" && b.model.page() == Page::Main);
    b.press("Your run");
    CHECK(b.press("Forget it") && b.look().info == "You cannot go on with it then." && b.press("Forget it") && b.heard.all() == "forget");
}

/// In a range, in the middle of something that counts for a leaderboard: he is asked before the run takes him out of it, once, and reads why nobody
/// takes him along.
TEST(Run_FromWhereHisScoreCounts) {
    Bench b;
    const auto in_one_line = [](std::string text) {
        std::replace(text.begin(), text.end(), '\n', ' ');
        return text;
    };
    b.facts.attempt = true;
    b.facts.run = {.there = true, .mine = true, .with = "Ayse", .place = "Habs", .players = 2};
    b.model.toggle();
    CHECK(b.press("Your run") && b.press("Go on") && b.heard.calls.empty());
    CHECK(in_one_line(b.look().title) == "Your score will not count any more" && b.labels() == "Go on all the same, Back");
    check_fits(b.look(), "a run instead of his score");
    CHECK(b.press("Back") && b.model.page() == Page::Run && b.press("Go on") && b.press("Go on all the same"));
    CHECK(b.heard.all() == "go on" && b.model.page() == Page::Main);
    // The answer to another question is none to this one, and it goes with the run and with the attempt.
    b.press("Host");
    b.model.press({What::GoOn, Command::kAllTheSame, {}});
    CHECK(b.heard.calls.empty() && b.model.page() == Page::AskSpoil && b.press("Back"));
    for (const bool gone : {true, false}) {
        CHECK(b.press("Your run") && b.press("Go on") && b.model.page() == Page::AskSpoil);
        b.facts.run.there = !gone;
        b.facts.attempt = gone;
        b.look();
        CHECK(b.model.page() == Page::Main && b.heard.calls.empty());
        b.facts.run.there = b.facts.attempt = true;
    }
    // It cannot begin at the moment, or he is in a run of his own: then there is nothing to ask.
    b.heard.stays_because = "You are in the middle of a run of your own.";
    b.facts.own_run = true;
    CHECK(b.press("Your run") && b.press("Go on") && b.heard.all() == "go on" && b.model.page() == Page::Main);

    b.facts.own_run = false;
    b.facts.run = {.there = true, .with = "Hanna", .players = 2, .step = Back::Resting};
    CHECK(b.press("Your run") && in_one_line(b.look().info) == "Next: For 2 Nobody takes you along while your score counts here.");
    check_fits(b.look(), "he waits, and his score counts");
    // In another version of the game nobody would take him along at home either.
    b.facts.why_not = "This mod is for version 20261115D of the game. You have 20261221A.";
    CHECK(in_one_line(b.look().info) == "Next: For 2 You cannot join at the moment.");
    b.facts.why_not.clear();
    CHECK(b.press("Go on alone"));
    CHECK_EQ(in_one_line(b.look().info), std::string("It is a run of your own then, and nobody takes you along any more. Your score here will not count."));
    check_fits(b.look(), "a run of his own instead of his score");
    CHECK(b.press("Go on") && b.heard.all() == "go on" && b.model.page() == Page::Main);
    b.facts.attempt = false;
    b.press("Your run");
    CHECK(in_one_line(b.look().info) == "Next: For 2 You cannot join at the moment.");
}

/// He has opened his game first, and his friends are with him in his hub. From there he goes on with all of them; but not out of the middle of a run.
TEST(Run_OfItsHostWhoseGameIsOpen) {
    Bench b;
    b.facts.run = {.there = true, .mine = true, .with = "Ayse", .place = "Habs", .players = 4};
    b.model.toggle();
    for (const int others : {0, 1, 3}) {
        b.play_with(State::Hosting, others);
        const std::string kicks = others == 0 ? "" : others == 1 ? "Kick, " : "Kick, Kick, Kick, ";
        CHECK_EQ(b.labels(), "Leave, Your run, " + kicks + "Options");
        check_fits(b.look(), "a host with a run to go on with");
        CHECK(b.press("Your run") && b.look().title == "Your run with Ayse" && b.labels() == "Go on, Forget it, Back");
        CHECK(b.press("Go on") && b.heard.all() == "go on" && b.model.page() == Page::Main);
    }
    b.press("Your run");
    b.facts.own_run = true;
    CHECK(b.look().title == "Your game" && b.labels() == "Leave, Kick, Kick, Kick, Options");
    b.model.press({What::OpenRun, 0, {}});
    b.model.press({What::GoOn, 0, {}});
    CHECK(b.heard.calls.empty() && b.model.page() == Page::Main);
    // Somebody's guest is where his host is.
    b.facts.own_run = false;
    for (const bool mine : {false, true}) {
        b.facts.run.mine = mine;
        b.play_with(State::Connected);
        CHECK_EQ(b.labels(), std::string("Leave, Options"));
    }
    b.facts.run.mine = false;
    b.play_with(State::Hosting);
    CHECK_EQ(b.labels(), std::string("Leave, Kick, Options"));
}

TEST(Panel_NamesGiveWay) {
    Bench b;
    b.play_with(State::Hosting, 2);
    b.facts.players[1].name = "Captain Meatball the Second";
    b.model.toggle();
    CHECK_EQ(b.look().rows[1].name, std::string("Captain Me…"));  // the number and the button stay
    b.facts.state = State::Searching;
    b.press("Search");
    b.facts.games = {{"Captain Meatball the Second", "a", 1, 4, false, true}};
    CHECK_EQ(b.look().rows[0].name, std::string("Captain Meat…"));  // the place of the button is free
    // Every feature can be read beside its reason.
    b.facts.state = State::Idle;
    b.press("Back");
    b.press("Options");
    for (const char* why : {"by you", "crash", "errors", "not possible"}) {
        b.facts.stopped = {{"local player", why, std::string_view(why) != "not possible"}};
        REQUIRE(b.look().rows.size() == 8);
        CHECK_MSG(b.look().rows[7].name == "local player", "%s", why);
    }
}

TEST(Panel_NamesCannotGiveOrders) {
    Bench b;
    b.play_with(State::Hosting, 1);
    b.facts.players[1].name = "<size=900>A</size>";
    b.model.toggle();
    CHECK(b.look().rows[1].name.find('<') == std::string::npos && b.look().rows[1].name.starts_with("‹size"));
    b.press("Kick");
    CHECK(b.look().title.find('<') == std::string::npos);
    b.press("No");
    b.facts.my_name = "<b>Ada";  // nor can his own
    b.facts.has_a_name = true;
    b.press("Options");
    CHECK_EQ(b.look().rows[0].detail, std::string("‹b>Ada"));
    b.press("Change");
    CHECK_EQ(b.look().entry, std::string("‹b>Ada_"));
}
