// Messages outside of any connection: finding a host, and asking to be let in. Like wire.hpp this must
// never change, except that fields may be added at the end: it is how two different versions of the mod
// find out that they are different.
#pragma once

#include <string>
#include <vector>

#include "base/bytes.hpp"
#include "base/letters.hpp"

namespace coop::net::handshake {

enum class Type : u8 {
    Question = 1,  // is there a host?
    Answer = 2,
    Knock = 3,     // let me in; repeated until something comes back
    Refusal = 4,   // no. A yes is the first message of the new connection (session.cpp)
};

inline constexpr size_t kMaxVersion = 24;
inline constexpr size_t kMaxName = 128;  // bytes
inline constexpr size_t kMostAbout = 32;

/// About the run that a question has named.
enum class RunThere : u8 {
    NotAsked,
    Here,       // the host plays it now
    Elsewhere,  // he plays something else
};

/// What both sides need to know to say why they do not fit.
struct Version {
    u64 compat = 0;
    u32 game_build = 0;
    std::string text;

    void write(Writer& w) const {
        w.u64(compat);
        w.u32(game_build);
        w.str(text, kMaxVersion);
    }
    void read(Reader& r) {
        compat = r.u64();
        game_build = r.u32();
        text = r.str(kMaxVersion);
    }
};

struct Question {
    static constexpr Type kType = Type::Question;
    u32 mark = 0;  // comes back in the answer
    u64 run = 0;   // is this run played here? 0: that is not the question
    void write(Writer& w) const {
        w.u32(mark);
        w.u64(run);
    }
    void read(Reader& r) {
        mark = r.u32();
        run = r.remaining() >= 8 ? r.u64() : 0;
    }
};

struct Answer {
    static constexpr Type kType = Type::Answer;
    u32 mark = 0;
    Version version;
    u8 players = 0, max_players = 0;
    bool has_room = false;
    u64 host = 0;  // random number of the session, the same behind all its addresses
    std::string name;
    RunThere run = RunThere::NotAsked;
    letters::Shapes shapes = letters::Shapes::Unsaid;  // of the Chinese signs in his name
    void write(Writer& w) const {
        w.u32(mark);
        version.write(w);
        w.u8(players);
        w.u8(max_players);
        w.u8(has_room);
        w.u64(host);
        w.str(name, kMaxName);
        w.u8(u8(run));
        w.u8(u8(shapes));
    }
    void read(Reader& r) {
        mark = r.u32();
        version.read(r);
        players = r.u8();
        max_players = r.u8();
        has_room = (r.u8() & 1) != 0;
        host = r.u64();
        name = r.str(kMaxName);
        const u8 there = r.remaining() >= 1 ? r.u8() : u8(0);
        run = there <= u8(RunThere::Elsewhere) ? RunThere(there) : RunThere::NotAsked;
        shapes = letters::shapes_from(r.remaining() >= 1 ? r.u8() : u8(0));
    }
};

struct Knock {
    static constexpr Type kType = Type::Knock;
    u32 token = 0;  // of the connection, if the answer is yes
    Version version;
    u64 install_id = 0;
    u64 content_hash = 0;
    double sent_at = 0;  // clock of the one who knocks
    std::string name;
    std::vector<u8> about;  // Identity::about
    letters::Shapes shapes = letters::Shapes::Unsaid;
    void write(Writer& w) const {
        w.u32(token);
        version.write(w);
        w.u64(install_id);
        w.u64(content_hash);
        w.f64(sent_at);
        w.str(name, kMaxName);
        w.blob(about, kMostAbout);
        w.u8(u8(shapes));
    }
    void read(Reader& r) {
        token = r.u32();
        version.read(r);
        install_id = r.u64();
        content_hash = r.u64();
        sent_at = r.f64();
        name = r.str(kMaxName);
        // From here on nothing can be wrong with a knock: whoever has another version has to hear that, whatever that one writes here.
        Reader more(r.rest());
        const Bytes said = more.blob(kMostAbout);
        about.assign(said.begin(), said.end());
        shapes = letters::shapes_from(more.u8());
    }
};

struct Refusal {
    static constexpr Type kType = Type::Refusal;
    u32 token = 0;
    u8 reason = 0;
    Version version;
    u8 players = 0, max_players = 0;
    void write(Writer& w) const {
        w.u32(token);
        w.u8(reason);
        version.write(w);
        w.u8(players);
        w.u8(max_players);
    }
    void read(Reader& r) {
        token = r.u32();
        reason = r.u8();
        version.read(r);
        players = r.u8();
        max_players = r.u8();
    }
};

template <class Message>
void write(Writer& w, const Message& message) {
    w.u8(u8(Message::kType));
    message.write(w);
}

/// False if `body` is something else, or cut short. What follows the known fields is ignored.
template <class Message>
bool read(Bytes body, Message& message) {
    Reader r(body);
    if (r.u8() != u8(Message::kType)) return false;
    message.read(r);
    return r.ok();
}

}  // namespace coop::net::handshake
