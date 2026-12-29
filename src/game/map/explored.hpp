// What anybody has explored of a level is open for all (docs/MAP.md). A level has places: its rooms and the squares of its halls. Each machine
// reads off what its own game has opened for its own player and tells the host what is new. He adds everything up and keeps it on the run
// entity. Whoever lacks something opens it, all of it at once. It is a set that only grows, so nobody has to decide, refuse or put in order.
// When the level has ended he says it once more to everybody who still has to go through its end by himself.
//
// Knows the game only through LevelPort.
#pragma once

#include <array>
#include <vector>

#include "game/map/bits.hpp"
#include "game/run/run.hpp"
#include "rep/types.hpp"

namespace coop::rep {
class Replicator;
}

namespace coop::map {

/// The game's own book of what is open in the level that stands here.
class LevelPort {
public:
    /// The game has made it: my player is out of the generator's hands. Before that nothing can be opened.
    virtual bool has_record() = 0;
    /// The game has looked at another place since the last question, and may have opened it. Always at the first question in a scene.
    virtual bool moved() = 0;
    virtual void read(Bits& out) = 0;
    /// All at once: the game reckons its percentage once and tells its maps once.
    virtual void open(const Bits& these) = 0;

protected:
    ~LevelPort() = default;
};

/// The level that stands here. All who stand in the same one have the same of these.
struct Level {
    u64 run = 0;  // run::Run::id
    run::Stage stage;
    u32 plan = 0;  // a number for its rooms and halls: the same on all machines that have built the same level
    int size = 0;  // places, at most Bits::kMost
    friend bool operator==(const Level&, const Level&) = default;
};

/// Some of the places of a level on their way: the number of its plan, then one bit for each place, the lowest first.
class Message {
public:
    Message(const Level&, const Bits&);
    operator Bytes() const { return {bytes_.data(), size_}; }

private:
    std::array<u8, 4 + Bits::kMost / 8> bytes_{};
    size_t size_ = 0;
};
enum class Heard : u8 {
    Good,
    Nothing,  // empty
    Wrong,    // of another level, of another length, or with places that this one does not have
};
Heard read(Bytes, const Level&, Bits& out);

class Explored {
public:
    explicit Explored(LevelPort& port) : port_(port) {}

    // ---- the session
    void begin(rep::Replicator&, bool host);
    /// `alone`: only this feature stops, and the others play on.
    void stop(bool alone);
    void world_opened() { begun_ = false; }
    /// The host has said something else, or may have.
    void changed() { news_ = true; }
    /// What was on its way to him can be lost.
    void repaired() { news_ = true, asked_ = {}; }
    /// Host, from inside receive(): somebody has opened something.
    void heard(Bytes, rep::PeerId who);
    /// Host, when the level ends and before the next world opens: all that is open in it. Empty: nobody shares it with him.
    std::vector<u8> at_the_end();
    /// The others, when that world has opened: this was open in that level. Whoever still stands in it, because he was away, or was only just coming, goes
    /// through its end by himself, and his game reckons his results out of its own book: so it is opened at once.
    void ended(const run::LevelId&, Bytes at_the_end);

    // ---- frame
    /// Before the game's scripts. `visit`: the number of the scene. `here`: the level that stands in it, if somebody else was with my player when he
    /// went into it, or has come since; also when the world is not open for him yet, or not any more. Null: there is none. `says`: the run entity of the
    /// registry's world, if that is the world of this level.
    void update(double now, u32 visit, const Level* here, rep::EntityId says);
    /// After them.
    void late();

    // ---- what is
    /// In the last level that somebody else was in too, as far as this machine knows.
    Bits open() const { return kept_ | common_; }
    /// The host's side is there.
    bool shared() const { return begun_ && led_; }
    const Level& level() const { return level_; }

private:
    void hear();
    void hear_the_end();
    void open_what_is_shut();
    void withdraw();
    void publish();
    void tell();

    LevelPort& port_;
    rep::Replicator* registry_ = nullptr;
    bool host_ = false;
    double now_ = 0;

    Level level_;
    u32 visit_ = 0;
    rep::EntityId says_ = rep::kNoEntity;
    bool begun_ = false;  // with this level, in this world
    bool reads_ = false;  // what my player opens counts
    bool look_ = false;   // the game's book has to be read
    bool news_ = false;   // the field has not been read
    bool led_ = false;    // it is there
    bool complained_ = false;

    Bits mine_;    // open in my game
    /// Everything of this level that was ever open here. It outlives the world and the session: who has lost the connection and has loaded the
    /// level again brings along what he had found, also while he was alone.
    Bits kept_;
    Bits common_;  // what the host has said; on the host: what he knows of
    Bits said_;    // host: what stands in the field …
    rep::EntityId said_at_ = rep::kNoEntity;  // … of this entity
    Bits asked_;   // guest: told, and not in the field yet
    double asked_at_ = 0;
    std::vector<u8> ended_;    // guest: the host's last word about this level
    run::LevelId ended_level_;
};

}  // namespace coop::map
