// A guest gets back into the run that he has a note about, as soon as its host goes on with it, on whatever day
// (docs/MOD.md, 4). Looks for the host while nothing else is under way, tells the player, waits a few seconds and goes.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "mod/notes.hpp"
#include "mod/session_control.hpp"
#include "net/discovery.hpp"

namespace coop::mod {

/// What it needs from the mod.
class ReunionPort {
public:
    /// A run that is not hosted by my player, of the profile that is played. Null: none.
    virtual const Note* run_to_come_back_to() = 0;
    virtual void forget_that_run() = 0;
    /// Nothing is in the way of joining somebody now, and nothing of his own would end by it.
    virtual bool is_free() = 0;
    virtual net::SearchConfig search_config() = 0;  // number of the version, ports, networks
    virtual std::unique_ptr<net::DatagramSocket> open_search_socket() = 0;
    virtual net::Identity identity() = 0;
    /// SessionControl::come_along().
    virtual bool come_along(const net::Endpoint& host, u64 run) = 0;
    virtual void tell(const std::string& text) = 0;

protected:
    ~ReunionPort() = default;
};

class Reunion {
public:
    enum class Step : u8 {
        None,          // there is no such run
        Stopped,       // nobody fetches him before the next start of the game, or before start_again()
        Resting,       // he cannot join anybody at the moment
        Looking,
        Elsewhere,     // the host is there and plays something else
        OtherVersion,  // he plays the run, or is there, with another version
        Full,          // he plays the run, and there is no room
        Soon,          // seconds() until he is on his way
        Joining,       // … or in that game
    };

    static constexpr double kNotice = 5;           // seconds from the message until he goes
    static constexpr double kMessageWaits = 10;    // the longest time for the message to be up …
    static constexpr double kPanelIsOpen = 30;     // … and for him to close the panel
    static constexpr double kAlone = 4;            // of looking, until he reads that he will be fetched
    static constexpr double kLongEnough = 60;      // a game that has lasted for so long was no vain try
    static constexpr int kTries = 3;
    static constexpr double kAskEvery = 2, kForgetAfter = 7, kNetworksEvery = 10, kLookAtHimEvery = 1;

    explicit Reunion(ReunionPort& port) : port_(port) {}

    /// Every frame, after the session. `idle`: no game, and no try to get into one, is under way.
    void update(double now, bool idle);
    /// The last game or try has ended. `his`: it was a game of the host of that run.
    void over(const Ending& ending, bool his);
    /// What the player sees: a message of the mod waits until it can be shown; the panel is open.
    void sees(bool message_waits, bool panel_open) { message_waits_ = message_waits, panel_open_ = panel_open; }

    void stop();
    void start_again();

    Step step() const { return step_; }
    /// While Soon.
    double seconds() const { return left_; }
    /// What the host is called now, or was then.
    const letters::Name& host() const { return host_; }

private:
    enum class News : u8 { Waits, Elsewhere, OtherVersion, Full, kCount };

    void look(const Note& note);
    void count_down(const net::FoundHost& host);
    bool is_news(News news);
    void rest(Step step);

    ReunionPort& port_;
    std::unique_ptr<net::LanSearch> search_;
    Step step_ = Step::None;
    u64 run_ = 0;
    letters::Name host_;
    bool stopped_ = false;
    int tries_ = 0;
    bool told_[size_t(News::kCount)] = {};
    bool on_the_way_ = false;  // come_along() has said yes, and it is not over
    bool message_waits_ = false, panel_open_ = false;

    double now_ = 0, clock_ = 0;  // the second one stands still when the machine does
    bool started_ = false, free_ = false;
    double look_at_him_ = 0, networks_at_ = 0, looking_since_ = 0;
    double left_ = 0, message_left_ = 0, panel_left_ = 0;
    double before_ = 0;
    bool just_told_ = false;
};

}  // namespace coop::mod
