// The panel over the whole mod: what it shows is what is, and what the player presses happens.
#include <sstream>

#include "game/panel/layout.hpp"
#include "game/panel/mod_link.hpp"
#include "game/panel/text.hpp"
#include "old_versions.hpp"
#include "run.hpp"

using namespace coop;
using namespace coop::mod;
using session::State;

namespace {

/// Presses buttons by their label, one per frame, as the player sees them.
struct Player {
    Run& r;
    panel::ModLink link{*r.mod};
    panel::Model model{link};

    const panel::View& look() {
        r.frame();
        model.update(model.open() ? link.facts(TestClock::now) : link.state_only(), TestClock::now);
        return model.view();
    }
    bool press(std::string_view label) {
        for (const panel::Piece& p : panel::lay_out(look()).pieces) {
            if (p.text != label || p.command.what == panel::Command::What::None) continue;
            model.press(p.command);
            look();
            look();
            return true;
        }
        return false;
    }
    std::string rows() {
        std::string out;
        for (const panel::Row& row : look().rows) out += (out.empty() ? "" : " / ") + row.name + " (" + row.detail + ")";
        return out;
    }
};

}  // namespace

TEST(PanelLink_AGameFromTheHostsSide) {
    Run r("link-host");
    write_all(r.folder / "mod/coop.cfg", "name=Hanna\n");
    r.start();
    r.player = 1;
    Player p{r};
    CHECK(!p.look().open);
    p.model.toggle();
    CHECK(p.look().title == "Not connected" && p.look().info == "My address 10.0.0.1");
    r.excuse = "Finish the introduction first.";
    CHECK(p.press("Host") && p.look().title.starts_with("Finish the introduction") && r.state() == State::Idle);
    r.excuse.clear();
    CHECK(p.press("Host") && r.state() == State::Hosting);
    r.doing = "Waiting for the others";
    CHECK(p.look().title == "Your game is open" && p.rows() == "Hanna (host, you)");
    CHECK(p.look().info.starts_with("Waiting for the others\nMy address"));
    r.friend_joins();
    r.run(3);
    const std::string rows = p.rows();
    CHECK_MSG(rows.starts_with("Hanna (host, you) / Ayse (") && rows.ends_with(" ms)"), "%s", rows.c_str());
    r.watches = 1;
    CHECK_EQ(p.rows(), std::string("Hanna (host, you) / Ayse (watching)"));
    r.watches = net::kNoPeer;
    CHECK(p.press("Kick") && p.look().title == "Kick Ayse?");
    CHECK(p.press("Kick"));
    r.run(1);
    CHECK_EQ(p.rows(), std::string("Hanna (host, you)"));
    CHECK(r.other.session->end_reason() == net::EndReason::Kicked);
    CHECK(p.press("Leave") && r.state() == State::Idle);
}

/// "port" in coop.cfg: what the panel shows as my address is what a friend has to type.
/// Ada has this version and looks for Hanna, who still has an old one. Hanna's game says nothing to her about it, so Ada has to read who of the two needs another one.
TEST(PanelLink_TheSearchSaysTheVersions) {
    for (const old::Version& v : old::kVersions) {
        Run r("link-search");
        write_all(r.folder / "mod/coop.cfg", "name=Ada\n");
        r.start();
        r.player = 1;
        Player p{r};
        p.look();
        auto hanna = r.net.open_at({net::ipv4(10, 0, 0, 2), net::kDefaultPort});
        p.model.toggle();
        CHECK(p.press("Search"));
        for (int i = 0; i < 100; i++) {
            p.look();
            std::array<u8, 1500> memory;
            size_t length = 0;
            for (net::Endpoint from; hanna->receive(memory, length, from);) {
                Reader q(Bytes(memory).first(length).subspan(net::wire::kHeader));
                if (q.u8() == 1) hanna->send(old::with(v.answer, q.u32()), from);
            }
        }
        CHECK_EQ(p.rows(), std::string("Hanna (mod ") + v.name + ", you " + kVersion + ")");
        CHECK(!p.press("Join"));
    }
}

TEST(PanelLink_AnotherPort) {
    Run r("link-port");
    write_all(r.folder / "mod/coop.cfg", "name=Hanna\nport=48000\n");
    r.start();
    r.player = 1;
    Player p{r};
    p.model.toggle();
    CHECK(p.press("Host") && r.state() == State::Hosting);
    const std::string info = p.look().info;
    CHECK_EQ(info, std::string("My address 10.0.0.1:48000"));
    const auto address = net::parse_endpoint(info.substr(info.rfind(' ')));
    REQUIRE(address.has_value());
    net::SessionConfig c;
    c.me.name = "Ayse";
    c.me.compat = compat(5);
    r.other.session = net::Session::join(r.net.open_at({net::ipv4(10, 0, 0, 2), 40000}), *address, c, r.other);
    r.run(1);
    CHECK(p.rows().find("Ayse") != std::string::npos);
}

TEST(PanelLink_AsAGuest) {
    Run r("link-guest");
    write_all(r.folder / "mod/coop.cfg", "name=Hanna\nlast_host=10.0.0.2\n");
    r.start();
    r.player = 1;
    net::SessionConfig c;
    c.me.name = "Bob";
    c.me.compat = compat(5);
    r.net.quality.min_latency = r.net.quality.max_latency = 0.02;
    r.other.session = net::Session::host(r.net.open_at({net::ipv4(10, 0, 0, 2), net::kDefaultPort}), c, r.other);
    REQUIRE(r.other.session != nullptr);
    Player p{r};
    p.model.toggle();
    CHECK(p.press("Search") && r.state() == State::Searching);
    r.run(3);
    CHECK_EQ(p.rows(), std::string("Bob (1 of 4)"));  // asked directly: the last host
    p.press("Back");
    CHECK(r.state() == State::Idle);
    CHECK(p.press("Join by address") && p.look().entry == "10.0.0.2_");
    CHECK(p.press("Join") && p.look().title == "Asking 10.0.0.2");
    r.run(3);
    const std::string rows = p.rows();
    CHECK_MSG(p.look().title == "The game of Bob" && rows.starts_with("Bob (host, ") && rows.ends_with(" ms) / Hanna (you)"), "%s", rows.c_str());
    p.press("Leave");
    p.press("Leave");
    CHECK(r.state() == State::Idle && p.look().title == "Not connected");
}

TEST(PanelLink_OutOfARunOfHisOwn) {
    Run r("link-own-run");
    write_all(r.folder / "mod/coop.cfg", "last_host=10.0.0.2\n");
    r.start();
    r.player = 1;
    Player p{r};
    p.model.toggle();
    r.own_run = true;
    CHECK(p.press("Join by address") && p.press("Join"));
    CHECK(r.state() == State::Idle && p.look().title == "Give up your own run?");
    CHECK(p.press("Join") && r.state() == State::Connecting);
}

TEST(PanelLink_Options) {
    Run r("link-options");
    write_all(r.folder / "mod/coop.cfg", "off=items\nown_body=off\n");
    r.start();
    r.player = 1;
    CHECK(r.own_body == std::vector<bool>{false});  // told at the start
    Player p{r};
    p.model.toggle();
    p.press("Options");
    const std::string name = "Name (" + r.mod->my_name() + ") / ";
    const std::string rest = "Show my body () / Friendly fire () / Respawns () / Mod when alone () / Leaderboard note () / Streamer mode ()";
    CHECK_EQ(p.rows(), name + rest + " / items (by you)");
    CHECK(p.press("Off") && r.own_body.back() && settings().text(key::kOwnBody) == "on");
    CHECK(p.press("Turn on") && r.items->feature.on());
    CHECK_EQ(p.rows(), name + rest);
    r.content = 0;
    p.press("Back");
    p.press("Host");
    CHECK_EQ(p.look().title, std::string("The game is still loading."));
}

/// The host turns the switch, before a game and in the middle of one. It is kept, and holds for his next games.
TEST(PanelLink_TheHostTurnsFriendlyFireOff) {
    Run r("link-fire");
    write_all(r.folder / "mod/coop.cfg", "name=Hanna  # me\n");
    r.start();
    r.player = 1;
    CHECK(r.own_rules == std::vector<run::Rules>{{}});  // on, unless somebody says otherwise
    Player p{r};
    p.model.toggle();
    p.press("Options");
    const auto turns = [&](bool on) {
        const panel::Row row = p.look().rows[2];
        CHECK(row.name == "Friendly fire" && row.button.label == (on ? "Off" : "On"));
        p.model.press(row.button.command);
        p.look();
        CHECK_EQ(p.look().rows[2].button.label, std::string(on ? "On" : "Off"));
        CHECK(r.own_rules.back().friendly_fire == on && settings().text(key::kFriendlyFire) == (on ? "on" : "off"));
    };
    turns(false);
    CHECK_EQ(read_all(r.folder / "mod/coop.cfg"), std::string("name=Hanna  # me\nfriendly_fire=off\n"));
    session::host();
    r.frame();
    r.friend_joins();
    r.run(1);
    CHECK(r.state() == State::Hosting);
    r.hosts_rules.friendly_fire = false;  // of whatever game: as the host he goes by his own switch
    turns(true);
    turns(false);
    CHECK_EQ(r.own_rules.size(), size_t(4));
    r.start();  // the next evening
    CHECK(r.own_rules == std::vector<run::Rules>{{.friendly_fire = false}} && !r.mod->rules().friendly_fire);
}

/// How a dead player comes back: kept as a word, and in the middle of a level it is for the next one.
TEST(PanelLink_Respawns) {
    using run::Respawns;
    Run r("link-respawns");
    write_all(r.folder / "mod/coop.cfg", "respawns=STRICT\n");
    r.start();
    r.player = 1;
    CHECK(r.own_rules.size() == 1 && r.own_rules[0].respawns == Respawns::Strict);
    Player p{r};
    p.model.toggle();
    p.press("Options");
    const auto row = [&] { return p.look().rows[3]; };
    const auto turns = [&](const char* to, const char* word) {
        p.model.press(row().button.command);
        p.look();
        CHECK_MSG(row().name == "Respawns" && row().button.label == to && run::word_for(r.own_rules.back().respawns) == std::string(word), "%s: %s", to, row().button.label.c_str());
        CHECK_EQ(read_all(r.folder / "mod/coop.cfg"), std::string("respawns=") + word + "\n");
    };
    CHECK_EQ(row().button.label, std::string("Strict"));
    turns("Relaxed", "relaxed");
    turns("None", "none");
    session::host();
    r.frame();
    r.hosts_rules = {.respawns = Respawns::None, .respawns_here = Respawns::Strict};
    CHECK(row().detail == "next level" && row().button.label == "None");
    turns("Strict", "strict");
    CHECK(row().detail.empty());
    write_all(r.folder / "mod/coop.cfg", "respawns=sometimes\n");  // nobody knows what that is
    r.start();
    CHECK(r.own_rules.back() == run::Rules{});
}

/// He is asked before he spoils a score, and "Leaderboard note" is kept.
TEST(PanelLink_LeaderboardNote) {
    Run r("link-note");
    write_all(r.folder / "mod/coop.cfg", "# mine\n");
    r.start();
    r.player = 1;
    Player p{r};
    p.model.toggle();
    p.press("Options");
    const auto row = [&] { return p.look().rows[5]; };
    CHECK(r.mod->score_note() && row().button.label == "On");
    p.model.press(row().button.command);
    p.look();
    CHECK(!r.mod->score_note() && row().button.label == "Off" && read_all(r.folder / "mod/coop.cfg") == "# mine\nscore_note=off\n");
    p.model.press(row().button.command);
    p.look();
    CHECK(r.mod->score_note() && row().button.label == "On");
}

/// "Streamer mode" is off until he turns it on, is kept, and counts at once on every page.
TEST(PanelLink_StreamerMode) {
    Run r("link-streamer");
    write_all(r.folder / "mod/coop.cfg", "# mine\nlast_host=10.0.0.2\n");
    r.start();
    r.player = 1;
    Player p{r};
    p.model.toggle();
    p.press("Join by address");
    CHECK_EQ(p.look().entry, std::string("10.0.0.2_"));
    p.press("Back");
    p.press("Options");
    const auto row = [&] { return p.look().rows[6]; };
    CHECK(!r.mod->streamer() && row().name == "Streamer mode" && row().button.label == "Off");
    p.model.press(row().button.command);
    CHECK(row().button.label == "On" && r.mod->streamer() && read_all(r.folder / "mod/coop.cfg") == "# mine\nlast_host=10.0.0.2\nstreamer=on\n");
    p.press("Back");
    p.press("Join by address");
    CHECK_EQ(p.look().entry, std::string("••••••••_"));
    r.start();  // his next evening
    CHECK(r.mod->streamer());
}

TEST(PanelLink_AGuestReadsWhatTheHostHasChosen) {
    struct Scene : Recorder {
        Scene() : Recorder("scene") {}
    };
    Run r("link-fire-guest");
    write_all(r.folder / "mod/coop.cfg", "last_host=10.0.0.2\nfriendly_fire=off\n");
    r.start();
    r.mod->modules().add<Scene>();
    r.mod->modules().install();
    r.player = 1;
    net::SessionConfig c;
    c.me.name = "Bob";
    c.me.compat = compat(5);
    r.other.session = net::Session::host(r.net.open_at({net::ipv4(10, 0, 0, 2), net::kDefaultPort}), c, r.other);
    REQUIRE(r.other.session != nullptr);
    Player p{r};
    p.model.toggle();
    p.press("Options");
    CHECK_EQ(p.look().rows[2].button.label, std::string("Off"));
    session::join("10.0.0.2");
    r.run(1);
    REQUIRE(r.state() == State::Connected);
    CHECK_EQ(p.rows(), "Name (" + r.mod->my_name() + ") / Show my body () / Friendly fire (on, by the host) / Respawns (relaxed, by the host) / Mod when alone () / Leaderboard note () / Streamer mode ()");
    r.hosts_rules.friendly_fire = false;
    CHECK_EQ(p.rows(), "Name (" + r.mod->my_name() + ") / Show my body () / Friendly fire (off, by the host) / Respawns (relaxed, by the host) / Mod when alone () / Leaderboard note () / Streamer mode ()");
    CHECK(p.look().rows[2].button.label.empty() && r.own_rules == std::vector<run::Rules>{{.friendly_fire = false}});
    // It holds also when the feature that hears of it has stopped.
    r.hosts_rules.friendly_fire = true;
    r.mod->modules().switch_off("scene", Off::Errors);
    CHECK_MSG(p.rows().find("Friendly fire (on, by the host)") != std::string::npos, "%s", p.rows().c_str());
    session::leave();
    r.run(1);
    CHECK(r.state() == State::Idle && p.look().rows[2].button.label == "Off");  // his own again
}

/// Typed in the middle of a game: a friend has it at once, whoever searches finds it, and the file keeps it. Everything else in the
/// file stays, and the log does not say it.
TEST(PanelLink_MyName) {
    Run r("link-name");
    write_all(r.folder / "mod/coop.cfg", "# mine\nname=Hanna   # the first\nport=47777\n");
    r.start();
    r.player = 1;
    Player p{r};
    p.model.toggle();
    CHECK(p.press("Host") && r.state() == State::Hosting);
    r.friend_joins();
    r.run(1);
    REQUIRE(r.other.session->state() == net::SessionState::Active);
    CHECK(p.press("Options") && p.press("Change") && p.look().entry == "Hanna_");
    for (int i = 0; i < 5; i++) p.press("Del");
    for (const char* key : {"O", "l", "g", "a", "_", "8", "Space", "S", ".", "Space"}) CHECK_MSG(p.press(key), "%s", key);
    CHECK(p.press("Save") && p.rows().starts_with("Name (Olga_8 S.) / "));
    r.run(0.5);
    CHECK_EQ(r.other.session->peers()[0].name, std::string("Olga_8 S."));
    CHECK(session::player(0)->name == "Olga_8 S." && r.mod->my_name() == "Olga_8 S.");
    CHECK_EQ(read_all(r.folder / "mod/coop.cfg"), std::string("# mine\nname=Olga_8 S.   # the first\nport=47777\n"));
    CHECK(r.said("my player has another name") && !r.said("Olga"));
    r.mod.reset();
    CHECK(r.log_text().find("Olga") == std::string::npos);
    r.start();
    CHECK(r.mod->my_name() == "Olga_8 S." && r.mod->has_a_name());
}

/// A name in the letters of his own language, as the installer writes it: the friend reads it like that, and what he adds in the game stands behind it.
TEST(PanelLink_ANameInHisOwnLetters) {
    const char* const names[] = {"Işıl Çağrı", "Łukasz Żółć", "Дмитрий Ёж", "Ελένη", "محمد علي", "דניאל", "佐藤 さくら", "김민준", "สมชาย ใจดี", "Ada 🎯"};
    for (const std::string name : names) {
        Run r("link-name-letters");
        write_all(r.folder / "mod/coop.cfg", "name=" + name + "\n");
        r.start();
        r.player = 1;
        Player p{r};
        p.model.toggle();
        CHECK(p.press("Host") && r.state() == State::Hosting);
        r.friend_joins();
        r.run(1);
        REQUIRE(r.other.session->state() == net::SessionState::Active);
        CHECK_EQ(r.other.session->peers()[0].name, name);
        CHECK(p.press("Options") && p.press("Change") && p.look().entry == panel::plain(name + "_"));
        CHECK(p.press("Save"));
        CHECK_EQ(read_all(r.folder / "mod/coop.cfg"), "name=" + name + "\n");
        for (const char* key : {"Change", "Space", "V"}) CHECK(p.press(key));
        CHECK(p.press("Save"));
        r.run(0.5);
        CHECK_EQ(r.other.session->peers()[0].name, name + " V");
        CHECK_EQ(read_all(r.folder / "mod/coop.cfg"), "name=" + name + " V\n");
    }
}

/// Whose shapes the Chinese signs of his name have says a line beside it, which the installer writes. The friend gets it with the name, also when he searches. It stays for
/// as long as one of these signs is left in what he makes of it with the keys, which write none, and goes with the last one.
TEST(PanelLink_TheShapesOfHisName) {
    using letters::Shapes;
    for (const auto& [line, said] : {std::pair{"name_shapes=japan\n", Shapes::Japan}, {"Name_Shapes = HongKong  # by the installer\n", Shapes::HongKong}, {"name_shapes=\n", Shapes::Unsaid}, {"name_shapes=ja\n", Shapes::Unsaid}, {"", Shapes::Unsaid}}) {
        Run r("link-name-shapes");
        const std::string file = "# mine\n" + std::string(line) + "name=田中直樹\nport=47777\n";
        write_all(r.folder / "mod/coop.cfg", file);
        r.start();
        CHECK_EQ(r.said("counts as not said"), std::string(line) == "name_shapes=ja\n");
        r.player = 1;
        Player p{r};
        p.model.toggle();
        CHECK(p.press("Host") && r.state() == State::Hosting);
        r.friend_joins();
        r.run(1);
        REQUIRE(r.other.session->state() == net::SessionState::Active);
        const auto there = [&] { return r.other.session->peers()[0].called(); };
        CHECK_MSG(there() == (letters::Name{"田中直樹", said}), "%s", line);
        CHECK(session::player(0)->called() == there());
        CHECK_EQ(p.look().rows[0].name, letters::alone("田中直樹", said));
        // He looks at it, saves it as it is, and changes something else.
        CHECK(p.press("Options") && p.press("Change") && p.press("Save"));
        CHECK_EQ(read_all(r.folder / "mod/coop.cfg"), file);
        CHECK(r.mod->show_own_body(true));
        r.run(0.5);
        CHECK(there() == (letters::Name{"田中直樹", said}) && r.mod->my_shapes() == said && read_all(r.folder / "mod/coop.cfg") == file + "own_body=on\n");
        // One sign less and a digit more: what is left of the signs is still of the name of which it was said.
        CHECK(p.press("Change") && p.press("Del") && p.press("2") && p.press("Save"));
        r.run(0.5);
        const auto is_there = [&](const letters::Name& name) {
            CHECK_MSG(there() == name && r.mod->my_shapes() == name.shapes && p.rows().starts_with("Name (" + letters::alone(name) + ")"), "%s: %s", line, p.rows().c_str());
        };
        is_there({"田中直2", said});
        std::string now = read_all(r.folder / "mod/coop.cfg");
        CHECK_MSG(now.find("name=田中直2\n") != now.npos && now.starts_with("# mine\n") && std::count(now.begin(), now.end(), '\n') == std::count(file.begin(), file.end(), '\n') + 1, "%s", now.c_str());
        r.mod.reset();
        r.start();
        CHECK(r.mod->my_name() == "田中直2" && r.mod->my_shapes() == said);
        // Without any of them it speaks of nothing any more, and does not wait there for the next name with such signs.
        r.mod->rename("Nora 2");
        CHECK(r.mod->my_shapes() == Shapes::Unsaid);
        now = read_all(r.folder / "mod/coop.cfg");
        CHECK_MSG(now.find("name=Nora 2\n") != now.npos && now.starts_with("# mine\n") && now.find("apan") == now.npos && now.find("ongkong") == now.npos, "%s", now.c_str());
        CHECK(!r.said("田") && !r.said("japan"));
    }
}

/// Somebody has written into coop.cfg while the game runs, over the cable: another name, or what is said about the one that is there. The mod reads the file again before it writes, and what is said
/// about one name never comes to stand beside another.
TEST(PanelLink_TheFileHasChangedMeanwhile) {
    using letters::Shapes;
    constexpr const char *kPlain = "name=田中直樹\n", *kJapan = "name=田中直樹\nname_shapes=japan\n", *kOther = "name=王小明\nname_shapes=china\n";
    struct {
        const char *before, *meanwhile, *key, *name, *after;
    } const all[] = {
        {kPlain, kJapan, "2", "田中直樹2", "name=田中直樹2\nname_shapes=\n"},              // as the page has shown it to him
        {kPlain, kJapan, "", "田中直樹", kJapan},                                          // he has only looked at it: what is written there stays, for the next start
        {kJapan, kOther, "", "田中直樹", kJapan},                                          // this is not the name that he has, and he saves that one
        {kJapan, kOther, "2", "田中直樹2", "name=田中直樹2\nname_shapes=japan\n"},
        {kJapan, kPlain, "2", "田中直樹2", "name=田中直樹2\nname_shapes=japan\n"},
    };
    for (const bool looked : {false, true})
        for (const auto& t : all) {
            Run r("link-name-meanwhile");
            write_all(r.folder / "mod/coop.cfg", t.before);
            r.start();
            const Shapes said = r.mod->my_shapes();
            write_all(r.folder / "mod/coop.cfg", t.meanwhile);
            std::string more;
            if (looked) r.mod->show_own_body(true), more = "own_body=on\n";  // that reads the file as well
            r.player = 1;
            Player p{r};
            p.model.toggle();
            CHECK(p.press("Options") && p.press("Change") && (!*t.key || p.press(t.key)) && p.press("Save"));
            CHECK(r.mod->my_name() == t.name && r.mod->my_shapes() == said);
            std::string now = read_all(r.folder / "mod/coop.cfg");
            if (const size_t at = now.find(more); !more.empty() && at != now.npos) now.erase(at, more.size());
            CHECK_MSG(now == t.after, "%s, then %s: %s", t.before, t.meanwhile, now.c_str());
        }
}

/// Whose shapes a name has is seen on every page on which it stands: in the search, in the list of the players, among the hosts of before, and on the page of a run that goes on.
TEST(PanelLink_EveryPageInHisShapes) {
    using letters::Shapes;
    const auto name = [](Shapes shapes) { return letters::alone("海骨の", shapes); };
    for (const Shapes his : {Shapes::Japan, Shapes::Taiwan, Shapes::Unsaid}) {
        Run r("link-pages");
        write_all(r.folder / "mod/coop.cfg", "name=割直\nname_shapes=korea\n");
        r.start();
        r.player = 1;
        net::SessionConfig c;
        c.me.name = "海骨の";
        c.me.shapes = his;
        c.me.compat = compat(5);
        const auto opens = [&] { r.other.session = net::Session::host(r.net.open_at({net::ipv4(10, 0, 0, 2), net::kDefaultPort}), c, r.other); };
        opens();
        const auto shows = [&](const std::string& page, const char* which) { CHECK_MSG(page.find(name(his)) != page.npos, "%s, %s: %s", std::string(letters::word_for(his)).c_str(), which, page.c_str()); };
        {
            Player p{r};
            p.model.toggle();
            CHECK(p.press("Search"));
            r.run(3);
            shows(p.rows(), "search");
            CHECK(p.press("Join"));
            r.run(3);
            REQUIRE(r.state() == State::Connected);
            shows(p.look().title, "in his game");
            shows(p.look().rows[0].name, "the players");
        }
        Note n;
        n.run = 5, n.players = 2, n.world = {1}, n.place = "Habs";
        session::note(n);
        r.other.session.reset();
        r.run(400);
        for (const bool mine : {false, true}) {
            r.mod.reset();
            r.start();
            r.player = 1;
            Player p{r};
            p.model.toggle();
            shows(p.rows(), "recent");
            CHECK(p.press("Your run"));
            shows(p.look().title, mine ? "my run" : "his run");
            if (mine) break;
            shows(p.look().info, "his run, below");
            // And as the host of one in which he was.
            session::host();
            r.other.session = net::Session::join(r.net.open_at({net::ipv4(10, 0, 0, 2), 40000}), {net::ipv4(10, 0, 0, 1), net::kDefaultPort}, c, r.other);
            r.run(3);
            REQUIRE(r.state() == State::Hosting && session::player(1));
            n.run = 6, n.hosted = true;
            session::note(n);
            r.run(1);
        }
    }
}

/// It cannot be written that he has another name: until the game ends that one counts, with what is said about it.
TEST(PanelLink_AnotherNameThatCannotBeKept) {
    Run r("link-name-shapes-read-only");
    write_all(r.folder / "mod/coop.cfg", "name=田中直樹\nname_shapes=japan\n");
    r.start();
    std::filesystem::remove(r.folder / "mod/coop.cfg");
    std::filesystem::create_directories(r.folder / "mod/coop.cfg");
    CHECK(!r.mod->rename("田中直") && r.mod->my_name() == "田中直" && r.mod->my_shapes() == letters::Shapes::Japan);
    CHECK(!r.mod->rename("Ada") && r.mod->my_name() == "Ada" && r.mod->my_shapes() == letters::Shapes::Unsaid);
}

/// Not everything that stands in the file is shown: what cannot be seen, and what is longer than a name can be. Whoever only looks at his name keeps all of it,
/// whether he goes back or saves.
TEST(PanelLink_ANameThatHeDoesNotTouch) {
    const char* const names[] = {"علی\xE2\x80\x8Cرضا", "Ada 👩\xE2\x80\x8D🚀", "Ada ❤\xEF\xB8\x8F", "Maximiliana Alexandrovna von Hohenstein", "A\\B", "Ada"};
    for (const std::string name : names) {
        Run r("link-name-untouched");
        const std::string file = "name=" + name + "   # as it is\n";
        write_all(r.folder / "mod/coop.cfg", file);
        r.start();
        r.player = 1;
        Player p{r};
        p.model.toggle();
        CHECK(p.press("Options") && p.press("Change") && p.press("Back"));
        CHECK_EQ(read_all(r.folder / "mod/coop.cfg"), file);
        const std::string shown = r.mod->my_name();
        CHECK(p.press("Change") && p.press("Save"));
        CHECK_EQ(read_all(r.folder / "mod/coop.cfg"), file);
        CHECK_EQ(r.mod->my_name(), shown);
        // A name that he does change is the one that he sees.
        CHECK(p.press("Change") && p.press("Del") && (p.press("q") || p.press("Q")) && p.press("Save"));
        CHECK_EQ(read_all(r.folder / "mod/coop.cfg"), "name=" + r.mod->my_name() + "   # as it is\n");
        CHECK(r.mod->my_name() != shown);
    }
}

/// Somebody has written it into the file by hand. What he reads of it himself is what the others read.
TEST(PanelLink_ANameByHand) {
    Run r("link-name-by-hand");
    write_all(r.folder / "mod/coop.cfg", "name=<b>Ay\xE2\x80\xAEse\\n</b>\n");
    r.start();
    r.player = 1;
    Player p{r};
    p.model.toggle();
    CHECK(p.press("Host") && r.state() == State::Hosting);
    r.friend_joins();
    r.run(1);
    REQUIRE(r.other.session->state() == net::SessionState::Active);
    CHECK(r.mod->my_name() == "<b>Ayse/n</b>" && r.other.session->peers()[0].name == "<b>Ayse/n</b>");
    CHECK(p.press("Options") && p.press("Change") && p.look().entry == "‹b>Ayse/n‹/b>_");
}

/// Nothing of the names and addresses in the file is in the log, nor what is typed. What the others are called stands there only where
/// the player was told so.
TEST(PanelLink_WhatTheLogSays) {
    Run r("link-log");
    write_all(r.folder / "mod/coop.cfg", "name=Privat\nlast_host=100.77.88.99\nrecent=100.77.88.98 Geheim, 100.77.88.97:48123 Verborgen\nlog=debug\n");
    r.start();
    r.player = 1;
    Player p{r};
    p.model.toggle();
    CHECK_EQ(p.rows(), std::string("Geheim () / Verborgen ()"));
    CHECK(p.press("Host"));
    r.friend_joins();
    r.run(1);
    CHECK(p.press("Options") && p.press("Change") && p.press("Space") && p.press("Z") && p.press("w") && p.press("e") && p.press("i") && p.press("Save") && p.press("Back"));
    r.other.session->rename("Freund");
    r.run(1);
    CHECK_EQ(p.rows().substr(0, 32), std::string("Privat Zwei (host, you) / Freund"));
    CHECK(p.press("Leave") && p.press("End it"));
    net::SessionConfig c;
    c.me.name = "Gastgeber";
    c.me.compat = compat(5);
    r.other.session.reset();
    r.other.session = net::Session::host(r.net.open_at({net::ipv4(10, 0, 0, 2), net::kDefaultPort}), c, r.other);
    session::join("10.0.0.2");
    r.run(1);
    r.other.session->rename("Wirt");
    r.run(1);
    CHECK_EQ(p.look().title, std::string("The game of Wirt"));
    r.mod.reset();
    std::istringstream log(r.log_text());
    int told = 0;
    for (std::string line; std::getline(log, line);) {
        for (const char* secret : {"Privat", "Zwei", "Geheim", "Verborgen", "100.77.88", "48123", "10.0.0.2"}) CHECK_MSG(line.find(secret) == line.npos, "%s", line.c_str());
        for (const char* other : {"Ayse", "Freund", "Gastgeber", "Wirt"}) CHECK_MSG(line.find(other) == line.npos, "%s", line.c_str());
        told += line.find("told: ") != line.npos && (line.find("player 0") != line.npos || line.find("player 1") != line.npos);
    }
    CHECK_MSG(told >= 4, "%d", told);
}

TEST(PanelLink_ANameThatCannotBeKept) {
    Run r("link-name-lost");
    const std::string huge = "name=Hanna\n" + std::string(100000, 'x');  // more than there can be in it: nothing is read, and nothing written
    write_all(r.folder / "mod/coop.cfg", huge);
    r.start();
    r.player = 1;
    Player p{r};
    p.model.toggle();
    CHECK(p.press("Options") && p.press("Change") && p.look().entry == "_");
    CHECK(p.press("A") && p.press("d") && p.press("a") && p.press("Save"));
    CHECK(p.look().title.starts_with("Your name cannot be") && p.rows().starts_with("Name (Ada) / "));
    CHECK(p.press("Back") && p.press("Host") && p.rows() == "Ada (host, you)");  // it counts until the game ends
    CHECK(read_all(r.folder / "mod/coop.cfg") == huge);
}

/// The file cannot be written for a moment. The name counts all the same, also on the page where it is typed, and is in the file as
/// soon as something else can be written.
TEST(PanelLink_ANameThatIsKeptLater) {
    Run r("link-name-later");
    write_all(r.folder / "mod/coop.cfg", "port=47777\n");
    r.start();
    r.player = 1;
    Player p{r};
    p.model.toggle();
    std::filesystem::create_directories(r.folder / "mod/coop.cfg.new/x");  // in the way of the new file
    CHECK(p.press("Options") && p.press("Change") && p.press("A") && p.press("d") && p.press("a") && p.press("Save"));
    CHECK(p.look().title.starts_with("Your name cannot be"));
    std::filesystem::remove_all(r.folder / "mod/coop.cfg.new");
    CHECK(p.press("On") && !r.own_body.back());  // "Show my body"
    CHECK(p.press("Change") && p.look().entry == "Ada_");
    CHECK_EQ(read_all(r.folder / "mod/coop.cfg"), std::string("port=47777\nname=Ada\nown_body=off\n"));
}

/// Who has let me in stands on the first page, by the name that he has now, after the next start too; whom I have only asked does not.
TEST(PanelLink_HostsFromBefore) {
    Run r("link-recent");
    write_all(r.folder / "mod/coop.cfg", "name=Hanna\n");
    r.start();
    r.player = 1;
    net::SessionConfig c;
    c.me.name = "Bob";
    c.me.compat = compat(5);
    r.other.session = net::Session::host(r.net.open_at({net::ipv4(10, 0, 0, 2), net::kDefaultPort}), c, r.other);
    Player p{r};
    p.model.toggle();
    session::join("10.0.0.99");
    r.run(11);
    CHECK(r.state() == State::Idle && p.rows() == "10.0.0.99 ()");  // whom he has asked last, as long as nobody has let him in
    session::join("10.0.0.2");
    r.run(1);
    REQUIRE(r.state() == State::Connected);
    r.other.session->rename("Bert");
    r.run(0.5);
    CHECK(p.look().title == "The game of Bert" && p.press("Leave") && p.press("Leave") && r.state() == State::Idle);
    CHECK_EQ(p.rows(), std::string("Bert (10.0.0.2)"));
    CHECK(read_all(r.folder / "mod/coop.cfg").find("\nrecent=10.0.0.2 Bert\n") != std::string::npos);

    r.start();
    CHECK(r.said("settings: name, last_host, recent") && !r.said("Bert"));
    Player again{r};
    again.model.toggle();
    CHECK(again.look().heading == "Recent" && again.rows() == "Bert (10.0.0.2)");
    r.own_run = true;
    CHECK(again.press("Join") && again.look().title == "Give up your own run?" && r.state() == State::Idle);
    CHECK(again.press("Join") && r.state() == State::Connecting);
    r.own_run = false;
    r.run(1);
    CHECK(r.state() == State::Connected && again.look().title == "The game of Bert");
}

/// The friend who had the mod before this list was kept finds the last host in it, and nobody has to type anything.
TEST(PanelLink_TheLastHostOfAnOlderVersion) {
    Run r("link-older");
    write_all(r.folder / "mod/coop.cfg", "name=Hanna\nlast_host=100.64.1.2\n");
    r.start();
    r.player = 1;
    Player p{r};
    p.model.toggle();
    CHECK(p.look().heading == "Recent" && p.rows() == "100.64.1.2 ()");
    CHECK(p.press("Join") && p.look().title == "Asking 100.64.1.2");
    for (const char* nonsense : {"last_host=here\n", "last_host=255.255.255.255\n", "last_host=\n", "recent=, ,x\n"}) {
        write_all(r.folder / "mod/coop.cfg", nonsense);
        r.start();
        Player other{r};
        other.model.toggle();
        CHECK_MSG(other.look().heading.empty() && other.look().rows.empty(), "%s", nonsense);
    }
}

/// Questions to a feature are its own affair: a bad answer costs the feature and not the mod.
/// A run with a note: the page shows what stands in it and how far he is, and its buttons do what they say.
TEST(PanelLink_ARunThatGoesOn) {
    Run r("link-run");
    write_all(r.folder / "mod/coop.cfg", "name=Ayse\n");
    Note n;
    n.run = 77;
    n.names = {"Hanna"};
    n.players = 2;
    n.place = "Habs";
    n.world = {1};
    n.addresses = {{net::ipv4(10, 0, 0, 2), net::kDefaultPort}};
    const std::vector<u8> bytes = encode({n});
    write_all(r.folder / "inside/coop-runs.bin", std::string(bytes.begin(), bytes.end()));
    r.start();
    r.player = 1;
    r.run(0.5);
    Player p{r};
    p.model.toggle();
    CHECK(p.press("Your run") && p.look().title == "Your run with Hanna" && p.look().info == "Next: Habs, for 2\nWaiting for Hanna");
    CHECK(p.press("Stop waiting") && r.mod->reunion().step() == Reunion::Step::Stopped && p.press("Wait for Hanna"));
    r.run(0.1);
    CHECK(r.mod->reunion().step() == Reunion::Step::Looking);
    CHECK(p.press("Go on alone") && p.press("Go on"));
    CHECK(r.set_out.size() == 1 && p.look().title == "Not connected");
    CHECK(p.press("Your run") && p.press("Forget it") && p.press("Forget it"));
    CHECK(session::noted() == nullptr && !p.press("Your run"));

    // Its host has it again after a crash.
    n.hosted = true;
    n.names = {"Ayse"};
    const std::vector<u8> his = encode({n});
    write_all(r.folder / "inside/coop-runs.bin", std::string(his.begin(), his.end()));
    r.start();
    r.player = 2;
    Player h{r};
    h.model.toggle();
    CHECK(h.press("Your run") && h.look().title == "Your run with Ayse" && h.press("Go on"));
    CHECK_EQ(r.set_out.size(), size_t(2));
    // The same when he has opened his game first; and not while he plays one.
    session::host();
    r.frame();
    REQUIRE(r.state() == State::Hosting);
    CHECK(h.press("Your run") && h.press("Go on") && r.set_out.size() == 3);
    r.own_run = true;
    CHECK(!h.press("Your run") && r.mod->go_on() == "You are in the middle of a run of your own." && r.set_out.size() == 3);
}

TEST(PanelLink_AFeatureThatCannotAnswer) {
    Run r("link-answer");
    r.start();
    r.player = 1;
    r.frame();
    r.mod->modules().switch_off("content", Off::Errors);
    r.frame();
    const std::string why = r.mod->why_no_game();
    check_readable(why);
    CHECK_EQ(why, std::string("Without \"content\" there can be no game. More in the options."));
    session::host();
    r.frame();
    CHECK(r.state() == State::Idle);
    r.mod->switch_on("content");
    r.frame();
    CHECK(r.mod->why_no_game().empty());
}
