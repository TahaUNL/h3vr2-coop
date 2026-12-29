// The meat, metal and mustard of a level are there once, for all players: the stock that its vending machines work with, and
// the metal in each of its ammunition terminals. What anybody recycles comes in, what anybody buys goes out.
//
// Whoever uses a machine does it at once, by his own game. What has changed is read off afterwards as a difference, whatever
// has done it, and goes to the host as an act with a number. The host adds up, keeps the sum between nothing and what a
// machine holds, and writes it down together with the number of the last act of each player that is in it. Everybody shows
// this sum, with those of his own acts on top that are not in it yet. So nothing jumps back, and every act counts once,
// however long it is on its way and however often it is said.
#pragma once

#include <array>
#include <vector>

#include "game/world/messages.hpp"
#include "rep/replicator.hpp"

namespace coop::world {

class Stocks {
public:
    explicit Stocks(StockPort& port) : port_(port) {}

    // ---- the registry speaks about this level
    void begin(rep::Replicator&, bool host);
    /// `at`: where a terminal stands. `says`: the entity that says what is in it.
    void add(int machine, Key, Vec3 at, rep::EntityId says);
    /// From now on everything is this player's own, as he sees it at this moment. That is also so for the others when the
    /// host stops: without his list of the level they stop too.
    void leave();
    /// Host, from inside receive(): somebody has used a machine.
    void used(Bytes, rep::PeerId who);
    // client
    void changed(const rep::Entity&);
    /// What was on its way to the host is lost.
    void repaired();

    // ---- frame. `head`: my player's
    void update(Vec3 head);
    void late();

    // ---- what is
    /// Everything here is as the registry says, and nothing is under way.
    bool at_rest() const;
    /// Of the vending machines. Null: there is none in this scene, or nobody looks after them.
    const Units* vending() const;

private:
    struct Act {
        u32 number;
        Units by;
        bool sent = false;
    };
    struct Store {
        int machine;
        Key key;                                          // 0: the vending machines
        Vec3 at;
        rep::EntityId says;
        Units sum;                                        // of everything that the host knows of
        std::array<u32, size_t(rep::kMaxPeers)> counted;  // host: the last act of each player in it
        StockPort::Stock seen;                            // in the game, at the last look
        std::vector<Act> acts;                            // client: my player's that are not in the sum
        bool watched = true;                              // in this frame
        bool there = true;                                // in the game
        bool led = false;                                 // the host looks after it
        bool news = true;                                 // host: to be told. Client: to be heard
    };

    bool due(const Store&, Vec3 head) const;
    void look(Store&);
    void hear(Store&);
    void show(Store&);
    void pass_on();

    StockPort& port_;
    rep::Replicator* registry_ = nullptr;
    bool host_ = false;
    u32 frame_ = 0;
    std::vector<Store> stores_;
    /// Of my last act, whichever machine it was about. Never goes back: an act of an earlier time can still be on its way.
    u32 number_ = 0;
};

}  // namespace coop::world
