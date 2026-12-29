// This version of the mod and those that others still have, 0.2.1 and 0.1.3: whoever joins whom, both players are told that they need the
// same.
#include <array>
#include <span>

#include "old_versions.hpp"
#include "run.hpp"

using namespace coop;
using namespace coop::mod;
using session::State;
using namespace coop::old;

namespace {

/// What an old one reads of a message of ours: these fields in this order, and nothing behind them. They never change.
struct AsTheOldOnesRead {
    u32 mark = 0;
    u8 reason = 0, players = 0, most = 0;
    bool room = false;
    std::string version, name;
    bool ok = false;

    static AsTheOldOnesRead answer(Bytes body) {
        AsTheOldOnesRead a;
        Reader r(body);
        const bool type = r.u8() == 2;
        a.mark = r.u32();
        a.read_version(r);
        a.players = r.u8(), a.most = r.u8(), a.room = (r.u8() & 1) != 0;
        r.u64();
        a.name = r.str(128);
        a.ok = type && r.ok();
        return a;
    }
    static AsTheOldOnesRead refusal(Bytes body) {
        AsTheOldOnesRead a;
        Reader r(body);
        const bool type = r.u8() == 4;
        a.mark = r.u32(), a.reason = r.u8();
        a.read_version(r);
        a.players = r.u8(), a.most = r.u8();
        a.ok = type && r.ok();
        return a;
    }
    static AsTheOldOnesRead knock(Bytes body) {
        AsTheOldOnesRead a;
        Reader r(body);
        const bool type = r.u8() == 3;
        a.mark = r.u32();
        a.read_version(r);
        r.u64(), r.u64(), r.f64();
        a.name = r.str(128);
        a.ok = type && r.ok();
        return a;
    }

private:
    void read_version(Reader& r) {
        r.u64(), r.u32();
        version = r.str(24);
    }
};

/// The other headset: a socket with nobody behind it but the test.
struct Old {
    std::unique_ptr<net::SimSocket> socket;
    net::Endpoint from;

    Old(Run& r, u16 port) : socket(r.net.open_at({net::ipv4(10, 0, 0, 2), port})) {}
    /// What has come, one after the other. `kind`: the only one that may come.
    bool hear(Datagram& body, net::wire::Kind kind = net::wire::Kind::Message) {
        std::array<u8, 1500> memory;
        size_t length = 0;
        if (!socket->receive(memory, length, from)) return false;
        const Bytes d = Bytes(memory).first(length);
        CHECK(net::wire::open(d) == kind);  // nobody opens a connection to him, for one
        body.assign(d.begin() + net::wire::kHeader, d.end());
        return true;
    }
    template <class Message>
    bool hear(Message& message) {
        for (Datagram body; hear(body);)
            if (net::handshake::read(body, message)) return true;
        return false;
    }
};

const net::Endpoint kUs{net::ipv4(10, 0, 0, 1), net::kDefaultPort};

}  // namespace

TEST(Version_TheirNumbersAreOthers) {
    for (const Version& v : kVersions) {
        net::handshake::Knock knock;
        REQUIRE(net::wire::open(v.knock) == net::wire::Kind::Message && net::handshake::read(Bytes(v.knock).subspan(net::wire::kHeader), knock));
        CHECK(knock.version.compat == v.compat && knock.version.text == v.name && knock.version.game_build == 20261115 && knock.content_hash == 5);
        CHECK(knock.token == v.token && knock.name == "Ada" && knock.about.empty());
        CHECK(compat(knock.content_hash) != v.compat && std::string(kVersion) != knock.version.text);
    }
}

/// An old one searches and joins us. It makes its own sentence of the refusal: "Use the same mod version. Host: 0.3.0, you: 0.2.1."
TEST(Version_AnOldOneJoinsUs) {
    for (const Version& v : kVersions) {
        Run r("version-host");
        r.start();
        r.player = 1;
        r.frame();
        session::host();
        r.run(0.1);
        REQUIRE(r.state() == State::Hosting);
        Old ada(r, 40000);

        ada.socket->send(v.question, kUs);
        r.run(0.1);
        Datagram body;
        REQUIRE(ada.hear(body));
        const auto answer = AsTheOldOnesRead::answer(body);
        CHECK(answer.ok && answer.mark == v.mark && answer.version == kVersion && answer.players == 1 && answer.most == 4 && answer.room);
        CHECK(answer.name == r.mod->my_name());

        for (int i = 0; i < 5; i++) {
            ada.socket->send(v.knock, kUs);
            r.run(0.3);
        }
        for (int i = 0; i < 5; i++) {
            REQUIRE(ada.hear(body));
            const auto no = AsTheOldOnesRead::refusal(body);
            CHECK(no.ok && no.mark == v.token && no.reason == u8(net::RefuseReason::OtherVersion) && no.version == kVersion);
        }
        CHECK(!ada.hear(body));

        const std::string sentence = std::string("told: a player cannot join: mod ") + v.name + ", you have " + kVersion + ". Use the same version.";
        CHECK_EQ(r.times(sentence), 1);
        CHECK(r.state() == State::Hosting && r.mod->session()->players().size() == 1);

        // It knocks at a game that has just ended: it hears that, in words that it knows.
        session::leave();
        r.run(5);
        while (ada.hear(body)) {}
        ada.socket->send(v.knock, kUs);
        r.run(0.1);
        REQUIRE(ada.hear(body, net::wire::Kind::Closed));
        CHECK(body == Datagram({u8(v.token), u8(v.token >> 8), u8(v.token >> 16), u8(v.token >> 24), 3}));  // "The host has ended the game."
    }
}

/// We search and find an old one, and knock at it all the same.
TEST(Version_WeJoinAnOldOne) {
    for (const Version& v : kVersions) {
        Run r("version-guest");
        r.start();
        r.player = 1;
        r.frame();
        Old hanna(r, net::kDefaultPort);

        session::search(true);
        for (int i = 0; i < 100; i++) {
            r.frame();
            for (Datagram body; hanna.hear(body);) {
                Reader q(body);
                CHECK(q.u8() == 1);
                hanna.socket->send(with(v.answer, q.u32()), hanna.from);
                CHECK(q.ok());
            }
        }
        const auto found = r.mod->session()->found();
        REQUIRE(found.size() == 1);
        CHECK(found[0].name == "Hanna" && found[0].version == v.name && !found[0].compatible && found[0].run == net::RunThere::NotAsked);

        session::join("10.0.0.2");
        for (int i = 0; i < 100 && r.mod->session()->problem().empty(); i++) {
            r.frame();
            for (Datagram body; hanna.hear(body);) {
                const auto k = AsTheOldOnesRead::knock(body);
                if (!k.ok) continue;  // still a question
                CHECK(k.version == kVersion && k.name == r.mod->my_name());
                hanna.socket->send(with(v.refusal, k.mark), hanna.from);
            }
        }
        const std::string sentence = std::string("Use the same mod version. Host: ") + v.name + ", you: " + kVersion + ".";
        CHECK_EQ(r.mod->session()->problem(), sentence);
        CHECK(r.state() == State::Idle && r.said("told: " + sentence));
        check_readable(sentence);
    }
}
