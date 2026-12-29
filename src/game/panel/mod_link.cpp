#include "game/panel/mod_link.hpp"

#include "mod/mod.hpp"
#include "mod/settings.hpp"
#include "mod/version.hpp"

namespace coop::panel {

namespace {

constexpr double kAddressesEvery = 5;  // the Wi-Fi may come while the page is open

/// Beside the name of a feature on the page with the options.
const char* why(mod::Off off) {
    switch (off) {
        case mod::Off::No: break;
        case mod::Off::Setting: return "by you";
        case mod::Off::Crashed:
        case mod::Off::CrashedAgain: return "crash";
        case mod::Off::Unfit: return "not possible";
        case mod::Off::Errors: return "errors";
    }
    return "";
}

/// Beside a host whom he has found and cannot join.
std::string difference(const net::FoundHost& host, u32 my_build) {
    if (host.game_build != my_build) return "other game version";
    if (host.version != mod::kVersion) return "mod " + host.version + ", you " + mod::kVersion;
    return "other version";
}

}  // namespace

Facts ModLink::state_only() const {
    Facts f;
    f.state = mod::session::state();
    return f;
}

Facts ModLink::facts(double now) {
    Facts f = state_only();
    if (const mod::SessionControl* control = mod_.session()) {
        f.problem = control->problem();
        f.target = net::typed_text(control->target());
        f.seconds_left = control->seconds_left();
        f.offline = control->offline();
        f.most_players = control->most_players();
        double mine = 0;
        for (const net::Peer& p : control->players())
            if (p.local) mine = p.round_trip;
        for (const net::Peer& p : control->players()) {
            const bool host = p.id == net::kHostPeer;
            // The host knows how far everybody is from him; how far he is from here is my own number.
            f.players.push_back({p.id, letters::alone(p.called()), host ? mine : p.round_trip, host, p.local, p.silent, mod_.watching(p.id)});
        }
        for (const net::FoundHost& h : control->found()) f.games.push_back({letters::alone(h.called()), net::to_text(h.address), h.players, h.max_players, h.compatible, h.has_room, h.compatible ? "" : difference(h, mod_.game_build())});
    }
    f.why_not = mod_.why_no_game();
    f.own_run = mod_.in_own_run();
    f.doing = mod_.doing();
    if (now >= ask_again_) {
        ask_again_ = now + kAddressesEvery;
        addresses_.clear();
        for (const net::LocalNetwork& n : mod_.networks()) addresses_.push_back(n.address);
    }
    f.my_addresses = addresses_;
    f.my_port = mod_.port();
    f.last_host = mod::settings().text(mod::key::kLastHost);
    if (!mod::session::in_a_game())
        for (const mod::RecentHost& h : mod_.recent_hosts()) f.recent.push_back({letters::alone(h.called()), net::typed_text(h.address)});
    f.my_name = mod_.my_name();
    f.my_shapes = mod_.my_shapes();
    f.has_a_name = mod_.has_a_name();
    f.own_body = mod_.own_body();
    f.rules = mod_.rules();
    f.attempt = mod_.attempt_counts();
    f.score_note = mod_.score_note();
    f.streamer = mod_.streamer();
    if (const mod::Note* n = mod_.noted()) {
        mod::Reunion& back = mod_.reunion();
        const std::string with = n->hosted ? (n->names.empty() ? "" : letters::alone(n->called(0))) : letters::alone(back.host());
        f.run = {true, n->hosted, with, n->place, n->players, !n->world.empty(), back.step(), back.seconds()};
    }
    f.alone = !mod_.fits() ? Facts::Alone::Never : mod_.alone() ? Facts::Alone::On : mod_.asleep() ? Facts::Alone::Off : Facts::Alone::Later;
    for (size_t i = 0; i < mod_.modules().count(); i++) {
        const mod::Modules::State s = mod_.modules().state(i);
        if (s.off != mod::Off::No) f.stopped.push_back({s.name, why(s.off), s.can_return});
        else if (s.crashed) f.crashed.push_back(s.name);
    }
    return f;
}

void ModLink::host() { mod::session::host(); }
void ModLink::join(const std::string& address) { mod::session::join(address); }
void ModLink::leave() { mod::session::leave(); }
void ModLink::stop_waiting() { mod::session::stop_waiting(); }
void ModLink::kick(net::PeerId player) { mod::session::kick(player); }
void ModLink::search(bool on) { mod::session::search(on); }
bool ModLink::rename(const std::string& name) { return mod_.rename(name); }
bool ModLink::show_own_body(bool on) { return mod_.show_own_body(on); }
bool ModLink::set_friendly_fire(bool on) { return mod_.set_friendly_fire(on); }
bool ModLink::set_respawns(run::Respawns respawns) { return mod_.set_respawns(respawns); }
bool ModLink::set_mod_alone(bool on) { return mod_.set_alone(on); }
bool ModLink::set_score_note(bool on) { return mod_.set_score_note(on); }
bool ModLink::set_streamer(bool on) { return mod_.set_streamer(on); }
void ModLink::switch_on(const std::string& feature) { mod_.switch_on(feature); }
void ModLink::wait_for_host(bool on) { on ? mod_.reunion().start_again() : mod_.reunion().stop(); }
std::string ModLink::go_on() { return mod_.go_on(); }
void ModLink::forget_run() {
    if (const mod::Note* n = mod_.noted()) mod_.forget(n->run);
}

}  // namespace coop::panel
