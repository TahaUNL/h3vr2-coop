// What a line of the log can hold: nothing of a line that nobody wants, and of foreign texts nothing of a person.
#include "base/log.hpp"

#include <string>
#include <vector>

#include "base/letters.hpp"
#include "testing.hpp"

using namespace coop;

namespace {

std::vector<std::string> g_lines;
int g_made = 0;
std::string costly() { return g_made++, "text"; }

}  // namespace

TEST(Log_NothingIsMadeForALineThatNobodyWants) {
    g_lines.clear(), g_made = 0;
    log::set_sink([](log::Level, const char* line) { g_lines.push_back(line); });
    log::set_min_level(log::Level::Info);
    COOP_DEBUG("%s", costly().c_str());
    CHECK(g_made == 0 && g_lines.empty() && !log::wanted(log::Level::Debug));
    COOP_INFO("%s", costly().c_str());
    CHECK(g_made == 1 && g_lines == std::vector<std::string>{"text"});
    log::set_min_level(log::Level::Debug);
    COOP_DEBUG("%s", costly().c_str());
    CHECK(g_made == 2 && g_lines.size() == 2);
    log::set_sink(nullptr);
}

TEST(Log_ForeignTextsWithoutAPerson) {
    const auto same = [](const char* text) { CHECK_EQ(log::plain(text), std::string(text)); };
    const auto becomes = [](const char* text, const char* what) { CHECK_EQ(log::plain(text), std::string(what)); };
    becomes("Could not find file '/storage/emulated/0/x y/Vault/Ben's gun.json'.\n  at System.IO.File.Open (System.String path)", "Could not find file '(a path)\n  at System.IO.File.Open (System.String path)");
    becomes("denied: C:\\Users\\Ben\\save.json", "denied: (a path)");
    becomes("GET https://a.example/u/123?token=abc failed", "GET https://… failed");
    becomes("no route to 192.168.1.23:47777, or [100.101.102.103]", "no route to (an address):47777, or [(an address)]");
    becomes("User [12345678901234567] is unknown", "User [(a long number)] is unknown");
    same("System.NullReferenceException: Object reference not set to an instance of an object\n  at Footlong.Sosig.Update () \n  at A+<B>d__3.MoveNext ()");
    same("mod 0.3.0.1, 1.115.0, 20261115D, 3/4 of 12:34:56 at -1.5 2.25 10.5, index 2147483647, 300.1.1.1, 1.2.3, 0x1234567890123456789a, x/y, and/or");
    same("");
    same("'extref://footlong.base/ItemDef_AK47.b' is not a valid RefId (Parameter 'id')");  // which thing of the game it was
    becomes("no letters for '\xF1\x8E\x80\x80\xF3\x9F\xA3\xBF b' and \xF0\x9F\x98\x80", "no letters for '(drawn letters) b' and \xF0\x9F\x98\x80");
    for (const char* text : {"/", "://", "1.2.3.", "1.2.3.4", "C:", "'/a", "255.255.255.255x", "\xF1", "\xF3", "a\xF1\x80"}) log::plain(text);  // nothing is read behind the end
}

/// A name can look like a path, an address or the number of an account: it is one name all the same, and the sentence goes on behind it.
TEST(Log_NamesThatLookLikeSomethingElse) {
    static std::string name;
    log::set_names([](std::string_view text, log::By) {
        std::vector<log::Found> found;
        for (size_t at = 0; (at = text.find(name, at)) != text.npos; at++) found.push_back({at, name.size(), "player 1"});
        return found;
    });
    for (const char* his : {"Ben \\o/", "Ben /o/", "Ben /TR/", "/TR/ Ben", "Ben (/^^)/", "Ben D:/", "D:\\ Ben", "Ben ttv://benny", "ttv://benny", "Ben 10.20.30.40", "10.20.30.40", "123456789012345", "Ben 123456789012345", "7"}) {
        name = his;
        const auto becomes = [&](const std::string& text, const char* what) { CHECK_MSG(log::plain(text) == what, "%s: %s", his, log::plain(text).c_str()); };
        becomes(name + " has joined.", "player 1 has joined.");
        becomes("You are in the game of " + name + ".", "You are in the game of player 1.");
        becomes("no key '" + name + "' in '/data/x " + name + "/y'\n  at A", "no key 'player 1' in '(a path)\n  at A");
    }
    // What looks like something private stays that when a name is only a piece of it, and half a name that reaches out of it goes along.
    name = "10";
    CHECK_EQ(log::plain("from 10.0.0.2 to 10"), std::string("from (an address) to player 1"));
    name = "/data";
    CHECK_EQ(log::plain("in /data/users/x"), std::string("in (a path)"));
    name = "2 Bens";
    CHECK_EQ(log::plain("at 10.0.0.2 Bens house"), std::string("at (an address) house"));
    log::set_names(nullptr);
}

/// Whoever puts a name into a sentence does it with called(), and the log takes it out again by what is known here. Whole texts go through alone() as well, and are no names.
TEST(Log_NamesOfTheLastSentences) {
    using letters::Shapes;
    const auto last = [] { return letters::lately().empty() ? std::string() : letters::lately().front(); };
    letters::called("Anna B", Shapes::Unsaid);
    letters::alone("Co-op");
    CHECK_EQ(last(), std::string("Anna B"));
    letters::alone(letters::Name{"田中", Shapes::Japan});
    letters::called(letters::alone("田中", Shapes::Japan), Shapes::Japan);  // as it is written, however often
    CHECK(last() == "田中" && letters::lately()[1] == "Anna B");
    for (int i = 0; i < 100; i++) letters::called("Ben " + std::to_string(i), Shapes::Unsaid);
    letters::called("Ben 97", Shapes::Unsaid);
    CHECK(last() == "Ben 97" && letters::lately().size() == 24 && letters::lately()[1] == "Ben 99");
}
