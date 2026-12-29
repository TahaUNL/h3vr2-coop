// The logic of the co-op panel in the wrist menu, without anything of the game: which page is open, what
// it shows, and what a press does. The view (view.hpp) draws it.
//
//   every frame, after the session has carried out its orders:
//       if (!model.waits(the wrist menu is open, now) && model.update(facts, now)) draw(model.view());
//   when a button is pressed:
//       model.press(its command);
//
// A press changes the model at once and the picture with the next update(), so nothing flickers in between.
#pragma once

#include <string>
#include <vector>

#include "game/panel/view_model.hpp"
#include "game/run/run.hpp"
#include "mod/reunion.hpp"
#include "mod/session.hpp"

namespace coop::panel {

/// Everything the panel shows comes from here.
struct Facts {
    mod::session::State state = mod::session::State::Idle;
    std::string problem;       // why the last game or try has ended
    std::string why_not;       // there can be no game at this moment: the answer to everybody who asks for one
    bool own_run = false;      // he is in the middle of a run of his own, alone or as the host. Joining somebody ends it
    std::string doing;         // what this machine is doing or waiting for, or what he has to know about the scene where he stands
    std::string target;        // address of the host we ask
    double seconds_left = 0;   // while the host is away, and while reconnecting: until he is given up
    bool offline = false;      // my own machine has no network, so everybody else is silent

    // The names of other people stand here as letters::alone() has made them, with what is said about their Chinese signs.
    struct Player {
        net::PeerId id = 0;
        std::string name;
        double round_trip = 0;  // seconds; 0: not known
        bool host = false, me = false;
        bool silent = false;    // his headset is off, or the system menu is open
        bool watching = false;  // he is out until the next level
    };
    std::vector<Player> players;
    int most_players = net::kMaxPlayers;

    struct Game {
        std::string name, address;
        int players = 0, most_players = 0;
        bool compatible = true, has_room = true;
        std::string differs;  // when it is not compatible: what each of the two has, in a few words
    };
    std::vector<Game> games;  // found by the search

    std::vector<u32> my_addresses;  // the most useful one first
    u16 my_port = net::kDefaultPort;  // of a game that is hosted here
    std::string last_host;          // as it was typed
    struct Known {
        std::string name;           // empty: not known
        std::string address;
    };
    std::vector<Known> recent;      // hosts in whose games he has been, the last one first. While there is no game
    std::string my_name;            // as the others see it, and nothing around it
    letters::Shapes my_shapes = letters::Shapes::Unsaid;
    bool has_a_name = false;        // he has chosen it himself
    bool own_body = true;
    run::Rules rules;               // of the game that runs; without one of the games that he hosts
    bool attempt = false;           // what he does here goes to a leaderboard, as long as nobody comes and the mod sleeps
    bool score_note = true;         // before he goes in he is told when a score will not count
    bool streamer = false;          // others see what he sees: no address is to be read until he asks for it
    enum class Alone : u8 {
        On,     // the mod does its part when he plays alone too
        Off,    // it sleeps
        Later,  // it is to be off, but where he stands others have been, or could have been
        Never,  // it does not fit this version of the game, and sleeps: there is nothing to choose
    };
    Alone alone = Alone::On;

    /// A run that was played together and is not over.
    struct Run {
        bool there = false;
        bool mine = false;         // he is its host
        std::string with;          // the host, else who was with him; empty: not known
        std::string place;         // the level that comes
        int players = 1;           // … is for so many
        bool can_go_on = true;     // from here, without its host
        mod::Reunion::Step step = mod::Reunion::Step::None;  // how far a guest is with getting back into it
        double seconds = 0;        // Step::Soon
    } run;

    struct Stopped {
        std::string name;
        std::string why;         // one or two short words: "errors"
        bool can_return = true;  // before the next start of the game
    };
    std::vector<Stopped> stopped;  // features that are off
    std::vector<std::string> crashed;  // those that have crashed the last run, and are on all the same
};

/// What the player wants. Carried out later; the facts say whether it has worked.
class Wishes {
public:
    virtual void host() = 0;
    virtual void join(const std::string& address) = 0;
    virtual void leave() = 0;
    virtual void stop_waiting() = 0;
    virtual void kick(net::PeerId player) = 0;
    virtual void search(bool on) = 0;
    // What is kept. False: it cannot be, and counts until the game ends.
    /// A clean name, not empty.
    virtual bool rename(const std::string& name) = 0;
    virtual bool show_own_body(bool on) = 0;
    virtual bool set_friendly_fire(bool on) = 0;
    virtual bool set_respawns(run::Respawns respawns) = 0;
    virtual bool set_mod_alone(bool on) = 0;
    virtual bool set_score_note(bool on) = 0;
    virtual bool set_streamer(bool on) = 0;
    virtual void switch_on(const std::string& feature) = 0;
    /// Nobody is to take him along into that run, or somebody is again.
    virtual void wait_for_host(bool on) = 0;
    /// A sentence when he cannot; empty: he is on his way.
    virtual std::string go_on() = 0;
    virtual void forget_run() = 0;

protected:
    ~Wishes() = default;
};

class Model {
public:
    enum class Page : u8 { Main, Search, Address, Options, Name, Run, AskLeave, AskKick, AskJoin, AskGoOn, AskForget, AskSpoil };

    explicit Model(Wishes& wishes) : wishes_(wishes) {}

    /// The button beside the chat button.
    void toggle();
    /// The game's own panel wants the place, or the wrist menu is gone.
    void close();
    bool open() const { return open_; }
    /// Every frame. While the wrist menu is closed an open panel waits as it is: who turns his hand away does
    /// not have to type an address twice. After a minute it is closed. True: nothing is to be done.
    bool waits(bool menu_is_open, double now);
    /// A button of view(). One that no longer fits (the player has left meanwhile) does nothing.
    void press(const Command& command);

    /// True when view() has changed.
    bool update(const Facts& facts, double now);
    const View& view() const { return view_; }
    Page page() const { return page_; }

private:
    using State = mod::session::State;

    void go(Page page);
    void say(std::string text);
    bool possible();
    void join(const std::string& address, bool asked);
    bool asks_first(const Command& command);
    void type(int key);
    void write(const std::string& letter);
    void save_name();
    void chosen(bool kept);
    bool capitals() const;
    bool hides() const;
    std::string as_read(const std::string& address) const;
    Button show_button() const;
    void go_on();
    bool has_a_run_to_go_on_with() const;
    void keep_page_valid();
    void keep_round_trips();
    const Facts::Player* player(net::PeerId id) const;

    View draw() const;
    void draw_main(View& v) const;
    void draw_search(View& v) const;
    void draw_address(View& v) const;
    void draw_options(View& v) const;
    void draw_name(View& v) const;
    void draw_run(View& v) const;
    void draw_question(View& v) const;
    void add_players(View& v) const;
    void add_recent(View& v) const;
    void add_rules(View& v) const;
    void add_stopped(View& v) const;
    std::string status() const;

    Wishes& wishes_;
    Facts facts_;
    View view_;
    bool open_ = false;
    double seen_at_ = 0;
    Page page_ = Page::Main;
    double now_ = 0;
    std::string said_;         // the answer to a press; stands where the status is
    double said_until_ = 0;
    std::string typed_;        // an address or a name
    size_t from_before_ = 0;   // so many signs of that address stand there from the last time: he has not typed them
    double shown_until_ = 0;   // the addresses on this page, although they are to be hidden
    bool shift_ = false;       // the next letter is the other way round
    net::PeerId kicking_ = net::kNoPeer;
    std::string joining_;      // an address
    Command spoiling_;         // what would cost him his score
    int round_trips_[net::kMaxPlayers] = {};  // shown, in milliseconds
    double round_trips_at_ = -1e9;
};

/// 100.64.0.0/10: a network that Tailscale has made, through which friends elsewhere can join.
constexpr bool is_tailscale(u32 address) { return (address >> 22) == (net::ipv4(100, 64, 0, 0) >> 22); }

}  // namespace coop::panel
