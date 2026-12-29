// coop.cfg: what is read, what is written back, and what happens to a file that is broken.
#include <cctype>
#include <iterator>

#include "helpers.hpp"
#include "mod/files.hpp"
#include "mod/settings.hpp"
#include "net/random.hpp"

using namespace coop;
using namespace coop::mod;

TEST(Settings_DefaultsWithoutAFile) {
    TestFolder folder("settings-none");
    Settings s;
    s.load(folder / "coop.cfg");
    CHECK_EQ(s.text(key::kName, "Player"), std::string("Player"));
    CHECK_EQ(s.number(key::kPort, 47777, 1024, 65535), 47777.0);
    CHECK(s.flag(key::kOwnBody, true) && !s.flag("other", false));
    CHECK(s.list(key::kOff).empty() && s.hex(key::kInstall) == 0);
    CHECK(!files::exists(folder / "coop.cfg"));  // reading makes no file
    CHECK(s.set_flag(key::kOwnBody, false));
    CHECK_EQ(read_all(folder / "coop.cfg"), std::string("own_body=off\n"));
}

TEST(Settings_ReadsWhatPeopleWrite) {
    TestFolder folder("settings-read");
    write_all(folder / "coop.cfg",
              "\xEF\xBB\xBF# my settings\r\n"
              " Name = Quest A   # for the evening\r\n"
              "port=47778\r\n"
              "last_host=192.168.1.20:5000\r\n"
              "OWN_BODY = No\r\n"
              "\r\n"
              "off= Items , local player,,combat \r\n"
              "install=00ab12cd34ef5678\r\n"
              "no equals sign\r\n"
              "=nothing\r\n"
              "tag=#1\r\n"
              "port=47779");
    Settings s;
    s.load(folder / "coop.cfg");
    CHECK_EQ(s.text(key::kName), std::string("Quest A"));
    CHECK_EQ(s.number(key::kPort, 1, 1024, 65535), 47779.0);  // the last one counts
    CHECK_EQ(s.text(key::kLastHost), std::string("192.168.1.20:5000"));
    CHECK(!s.flag(key::kOwnBody, true));
    CHECK_EQ(s.hex(key::kInstall), u64(0x00ab12cd34ef5678));
    CHECK_EQ(s.text("tag"), std::string("#1"));
    const std::vector<std::string> off = s.list(key::kOff);
    REQUIRE(off.size() == 3);
    CHECK(off[0] == "items" && off[1] == "local player" && off[2] == "combat");
}

TEST(Settings_NonsenseGivesTheDefault) {
    TestFolder folder("settings-nonsense");
    write_all(folder / "coop.cfg", "port=seven\nport2=80\nport3=1e99\nport4=nan\nport5=48000x\nown_body=maybe\ninstall=xyz\ninstall2=12 34\n");
    Settings s;
    s.load(folder / "coop.cfg");
    for (const char* port : {"port", "port2", "port3", "port4", "port5"}) CHECK_EQ(s.number(port, 47777, 1024, 65535), 47777.0);
    CHECK(s.flag(key::kOwnBody, true) && !s.flag(key::kOwnBody, false));
    CHECK(s.hex(key::kInstall) == 0 && s.hex("install2") == 0);
}

TEST(Settings_AChangeLeavesTheRestAlone) {
    TestFolder folder("settings-change");
    const std::string path = folder / "coop.cfg";
    write_all(path, "# remark\r\nstage = 21\r\n  Own_Body =  on   # see my feet\r\ntake=on\r\n");
    Settings s;
    s.load(path);
    CHECK(s.set_flag(key::kOwnBody, false));
    CHECK(s.set(key::kLastHost, " 10.0.0.2 "));
    CHECK_EQ(read_all(path), std::string("# remark\r\nstage = 21\r\n  Own_Body =off   # see my feet\r\ntake=on\r\nlast_host=10.0.0.2\r\n"));
    Settings again;
    again.load(path);
    CHECK(!again.flag(key::kOwnBody, true) && again.text(key::kLastHost) == "10.0.0.2" && again.text("stage") == "21");
}

TEST(Settings_TakesOverWhatWasEditedMeanwhile) {
    TestFolder folder("settings-edited");
    const std::string path = folder / "coop.cfg";
    write_all(path, "name=A\n");
    Settings s;
    s.load(path);
    write_all(path, "name=B\nport=50000\n");
    CHECK(s.set_flag(key::kOwnBody, true));
    CHECK_EQ(read_all(path), std::string("name=B\nport=50000\nown_body=on\n"));
    CHECK_EQ(s.text(key::kName), std::string("B"));
}

/// What belongs together is written together, and an empty value only where something stood before.
TEST(Settings_SeveralAtOnce) {
    TestFolder folder("settings-several");
    const std::string path = folder / "coop.cfg";
    write_all(path, "# mine\nname=田中\n");
    Settings s;
    s.load(path);
    CHECK(s.set({{key::kName, "田"}, {key::kNameShapes, ""}}));
    CHECK_EQ(read_all(path), std::string("# mine\nname=田\n"));
    CHECK(s.set({{key::kName, "直"}, {key::kNameShapes, "japan"}}));
    CHECK_EQ(read_all(path), std::string("# mine\nname=直\nname_shapes=japan\n"));
    write_all(path, "name_shapes=korea  # by hand\nname=直\n");
    CHECK_EQ(s.text(key::kNameShapes), std::string("japan"));
    s.read_again();
    CHECK_EQ(s.text(key::kNameShapes), std::string("korea"));
    CHECK(s.set({{key::kName, "Ada"}, {key::kNameShapes, ""}}));
    CHECK_EQ(read_all(path), std::string("name_shapes=  # by hand\nname=Ada\n"));
}

TEST(Settings_WhatCannotBeReadIsNotWritten) {
    TestFolder folder("settings-huge");
    const std::string path = folder / "coop.cfg", huge = "name=A\n" + std::string(100000, 'x');
    write_all(path, huge);
    Settings s;
    s.load(path);
    CHECK(s.text(key::kName, "Player") == "Player");
    CHECK(!s.set(key::kName, "B"));
    CHECK_EQ(s.text(key::kName), std::string("B"));  // counts until the game ends
    CHECK(read_all(path) == huge);

    Settings nowhere;
    nowhere.load(folder / "no/such/folder/coop.cfg");
    CHECK(!nowhere.set(key::kName, "C"));
    CHECK_EQ(nowhere.text(key::kName), std::string("C"));

    std::filesystem::create_directories(folder / "folder.cfg");  // there, but not a file
    Settings odd;
    odd.load(folder / "folder.cfg");
    CHECK(!odd.set(key::kName, "D") && std::filesystem::is_directory(folder / "folder.cfg"));
}

/// Lines as people write them. A name and the hosts from before are changed: every other line stays as it is, and the next start knows both.
TEST(Settings_HandMadeFiles) {
    TestFolder folder("settings-by-hand");
    const std::string path = folder / "coop.cfg";
    const char* const lines[] = {"# a remark", "", "   ", "name", "name=", "name = Hanna", "NAME=Bob  # the old one", " name\t=\tCem", "recent=", "recent = 10.0.0.9 Otto, , 1.2.3 X # who", "Recent=nonsense", "last_host = ",
                                 "port=47777", "off=nothing", "own_body=off", "=x", "==", "#name=No", ";name=No", "name=<b>#1</b>", "stage=21", "\xEF\xBB\xBFname=Bom", "\tother = 1 # 2 # 3", "\xFF\xFE=\xFF"};
    const auto without_ours = [](const std::string& text) {
        std::vector<std::string> out;
        std::string_view rest = text;
        while (!rest.empty()) {
            std::string line(rest.substr(0, rest.find('\n')));
            rest.remove_prefix(std::min(line.size() + 1, rest.size()));
            if (line.ends_with('\r')) line.pop_back();
            std::string key = line.substr(0, std::min(line.find('='), line.size()));
            if (key.starts_with("\xEF\xBB\xBF")) key.erase(0, 3);
            std::erase_if(key, [](char c) { return c == ' ' || c == '\t'; });
            for (char& c : key) c = char(std::tolower(u8(c)));
            if (line.find('=') == line.npos || (key != "name" && key != "recent")) out.push_back(line);
        }
        return out;
    };
    net::Random random(11);
    for (int round = 0; round < 200; round++) {
        const char* const end = random.chance(0.3) ? "\r\n" : "\n";
        std::string text;
        for (int left = random.below(12); left > 0; left--) text += std::string(lines[random.below(int(std::size(lines)))]) + (left > 1 || random.chance(0.7) ? end : "");
        write_all(path, text);
        Settings s;
        s.load(path);
        CHECK(s.set(key::kName, "Ada") && s.set(key::kRecent, "10.0.0.2 Otto%2C %231"));
        CHECK_MSG(without_ours(read_all(path)) == without_ours(text), "round %d:\n%s\n-----\n%s", round, text.c_str(), read_all(path).c_str());
        Settings again;
        again.load(path);
        CHECK_MSG(again.text(key::kName) == "Ada" && again.text(key::kRecent) == "10.0.0.2 Otto%2C %231", "round %d:\n%s", round, read_all(path).c_str());
    }
}

/// What could not be written counts on, also when something else is changed, and is in the file with the next change that can be written.
/// What somebody has edited meanwhile stays.
TEST(Settings_WhatCouldNotBeWrittenComesLater) {
    TestFolder folder("settings-later");
    const std::string path = folder / "coop.cfg";
    write_all(path, "name=A\nport=50000\n");
    Settings s;
    s.load(path);
    std::filesystem::create_directories(path + ".new/x");  // in the way of the new file
    CHECK(!s.set(key::kName, "B") && !s.set(key::kName, "C") && !s.set_flag(key::kOwnBody, false));
    CHECK(s.text(key::kName) == "C" && !s.flag(key::kOwnBody, true));
    CHECK_EQ(read_all(path), std::string("name=A\nport=50000\n"));
    write_all(path, "name=A\nport=50001\n");
    std::filesystem::remove_all(path + ".new");
    CHECK(s.set(key::kLastHost, "10.0.0.2"));
    CHECK_EQ(read_all(path), std::string("name=C\nport=50001\nlast_host=10.0.0.2\nown_body=off\n"));
    write_all(path, "name=D\n");  // it is written: from now on the file is right again
    CHECK(s.set(key::kLastHost, "10.0.0.3") && s.text(key::kName) == "D" && s.flag(key::kOwnBody, true));
    // The next start knows nothing of what was never written.
    std::filesystem::create_directories(path + ".new/x");
    CHECK(!s.set(key::kName, "E"));
    std::filesystem::remove_all(path + ".new");
    s.load(path);
    CHECK(s.text(key::kName) == "D" && s.set(key::kPort, "50002"));
    CHECK_EQ(read_all(path), std::string("name=D\nlast_host=10.0.0.3\nport=50002\n"));
}

/// Any bytes: no crash, what is set comes back, and every other line survives.
TEST(Settings_AnyBytes) {
    TestFolder folder("settings-any");
    const std::string path = folder / "coop.cfg", letters = "ab=#; \t\n\r\xEF\xBB\xBF\x00\x01\xC3\xA7";
    net::Random random(7);
    for (int round = 0; round < 100; round++) {
        std::string content;
        for (int i = random.below(200); i > 0; i--) content += random.chance(0.5) ? letters[size_t(random.below(int(letters.size())))] : char(random.below(256));
        write_all(path, content);
        Settings s;
        s.load(path);
        std::string value;
        for (int i = random.below(20); i > 0; i--) value += char(random.below(256));
        CHECK(s.set("zz", value));
        const std::string kept = s.text("zz");
        Settings again;
        again.load(path);
        CHECK_EQ(again.text("zz"), kept);
        const std::string written = read_all(path);
        // Nothing before our line has changed, apart from the ends of the lines.
        auto without_ends = [](std::string s_) {
            std::erase_if(s_, [](char c) { return c == '\r' || c == '\n'; });
            return s_;
        };
        CHECK_MSG(without_ends(written).starts_with(without_ends(content)), "round %d", round);
        CHECK(again.set("zz", "1") && again.text("zz") == "1");
    }
}

TEST(Settings_LogShowsNoNamesAndAddresses) {
    TestFolder folder("settings-describe");
    write_all(folder / "coop.cfg", "name=Ayse\nname_shapes=japan\nlast_host=203.0.113.4\ninstall=1234abcd\nport=47778\noff=items, Bob\nstage=21\nBob = 203.0.113.4\nalone=Bob\nfriendly_fire=off\nrespawns=strict\nscore_note=off\nstreamer=on\nrecent=203.0.113.4 Bob\nport=47779\n");
    Settings s;
    s.load(folder / "coop.cfg");
    const std::string text = s.describe();
    CHECK_EQ(text, std::string("name, name_shapes, last_host, install, off 2 parts, alone with a value that it cannot have, friendly_fire off, respawns strict, score_note off, streamer on, recent, port 47779; 2 lines that are not known here"));
}

TEST(Files_WhatHeHasNamedIsNotInTheLog) {
    CHECK_EQ(files::without_its_name("Vault/Ben's gun.v2.json"), std::string("a file in Vault"));
    CHECK_EQ(files::without_its_name("Profile0/of/Ben.gz"), std::string("a file in Profile0"));
    CHECK_EQ(files::without_its_name("Ben.json"), std::string("a file"));
}

TEST(Files_NewestNumbersAreKept) {
    TestFolder folder("files-numbers");
    for (const char* name : {"0008_a.log", "0009_a.log", "0010_a.log", "0010_a-2.log", "0011_a.log", "12000_a.log", "notes.txt", "7_x", "0003"}) write_all(folder / name, "x");
    CHECK_EQ(files::next_name(folder.path).substr(0, 6), std::string("12001_"));
    files::keep_newest(folder.path, 3);
    std::vector<std::string> left;
    for (const files::Numbered& n : files::numbered(folder.path)) left.push_back(n.name);
    CHECK(left == (std::vector<std::string>{"0010_a-2.log", "0010_a.log", "0011_a.log", "12000_a.log"}));
    for (const char* name : {"notes.txt", "7_x", "0003"}) CHECK(files::exists(folder / name));  // not ours
    TestFolder empty("files-empty");
    CHECK_EQ(files::next_name(empty.path).substr(0, 5), std::string("0001_"));
    CHECK_EQ(files::next_name(empty / "not-there").substr(0, 5), std::string("0001_"));
}

TEST(Files_WriteReplacesInOneStep) {
    TestFolder folder("files-write");
    CHECK(files::write(folder / "a", "first") && files::write(folder / "a", "second"));
    CHECK_EQ(read_all(folder / "a"), std::string("second"));
    CHECK(!files::exists(folder / "a.new"));
    CHECK(!files::write(folder / "no/a", "x"));
    std::string content;
    CHECK(files::read(folder / "a", content, 100) == files::Read::Ok && content == "second");
    CHECK(files::read(folder / "a", content, 5) == files::Read::Failed && content.empty());
    CHECK(files::read(folder / "b", content, 5) == files::Read::Missing);
}
