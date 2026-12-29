// Who plays with whom: hosting, finding and joining a game, leaving, and getting back in by itself when
// the host was lost. For the other features; how it works: session_control.hpp.
#pragma once

#include <span>
#include <string>
#include <vector>

#include "mod/notes.hpp"
#include "net/session.hpp"

namespace coop::mod::session {

enum class State : u8 {
    Idle,
    Searching,     // looks for games in the network; otherwise like Idle
    Starting,      // hosting begins as soon as the port of the last game is free
    Hosting,
    Connecting,    // asks a host to let us in
    Connected,
    Leaving,       // still in the game for a few frames: what the others keep is put down
    Reconnecting,  // the host was lost, session_ended() has been called; tries again until the time is up
};

State state();
/// This machine is in a game. At the end of one that is over already when the features are told so: a feature that hears
/// session_ended() while this is true was only switched off itself, and the others play on.
inline bool in_a_game() {
    const State now = state();
    return now == State::Hosting || now == State::Connected || now == State::Leaving;
}

// Orders. They are carried out at the beginning of the next frame, and ignored when they do not fit the state.
void host();
/// "192.168.1.20", with ":port" when it is not the usual one.
void join(const std::string& address);
enum class Leave : u8 {
    Own,    // my player, or something here that will be the same the next time: nobody fetches him before the next start of the game
    Waits,  // a guest: he would like to come along again when the host goes on with the run
    Saved,  // a host: his game has saved the run, and the others hear that
};
/// Ends whatever is going on: a game, a try to get in, a search. A client puts down first what the others
/// keep (Module::ready_to_leave). `why`: a sentence for a player who has not ended it himself; the panel shows it until
/// he hosts, joins or searches.
void leave(const std::string& why = {});
void leave_like(Leave how, const std::string& why);
/// A guest gives up a host who is silent, or whom the mod tries to get back to. It is as when he is lost for good.
void stop_waiting();
void kick(net::PeerId player);
void search(bool on);

/// Everybody in the session, this machine included, by number. Empty without one. Valid until the next frame.
std::span<const net::Peer> players();
/// Null when nobody has this number. What somebody is called stands here and nowhere else: he can change it at any time.
const net::Peer* player(net::PeerId id);

/// On the host: the number by which this player's headset is known for good, whatever number he has in the session. 0: it has none, there is no
/// such player, or this machine is no host. Not for the log, and never to be sent.
u64 lasting_id(net::PeerId player);

// ---- a run that goes on (notes.hpp, reunion.hpp)

/// How a run that is played together stands now, for the day on which it goes on; or a new one. Who hosts, who was there, when, where the host can be
/// found and in which profile it counts is filled in here.
void note(Note run);
/// The one of the profile that is played. Null: none. Valid until the next frame.
const Note* noted();
/// It is over. Nothing happens when another one is noted.
void forget(u64 run);
/// What the feature "scene" wants to find again about the profile that is played, also after the next start of the game: its own bytes, a kilobyte at
/// most. Null: nobody knows which profile that is. Valid until the next keep().
const std::vector<u8>* kept();
void keep(std::vector<u8> bytes);
/// Host: this run is played here, and whoever knows it finds it. 0: none. Over with the game.
void plays(u64 run);
/// My player has been taken into this game because this run goes on there: into that one and into nothing else. 0: he has come by himself.
u64 joined_for();
/// The copy of the saves that is made before the first game of a start, now if there is none yet.
void copy_saves();
/// What the game has written into the files of this profile's saves in this frame is on the disk at its end, also when the battery is empty then.
void settle_saves();

/// This machine has no network at the moment, by what its system says: it is not the others who are away. False when nobody is in its game.
bool offline();

/// This machine is about to stand still (a scene that loads in one piece): the others wait up to so many
/// seconds before they give it up. 0: it is over. Without a call they wait one minute.
void announce_silence(double seconds);

}  // namespace coop::mod::session
