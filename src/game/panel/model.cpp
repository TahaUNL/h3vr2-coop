#include "game/panel/model.hpp"

#include <algorithm>
#include <cmath>
#include <initializer_list>

#include "base/mutation.hpp"
#include "game/panel/text.hpp"
#include "net/endpoint.hpp"
#include "net/names.hpp"

namespace coop::panel {

using What = Command::What;

namespace {

constexpr double kSaidFor = 8;            // seconds that an answer stays
constexpr double kShownFor = 10;          // seconds that he can read a hidden address
constexpr const char* kDot = "\u2022";
constexpr int kDots = 8;                  // for every address as many: nobody can count what is behind them
constexpr const char *kStreamer = "Streamer mode", *kIsOff = "Off: ";
constexpr double kWaitsFor = 60;          // seconds in the closed wrist menu
constexpr double kRoundTripsEvery = 2;    // every change of a text draws the whole menu anew
constexpr size_t kMostTyped = 21;         // "255.255.255.255:65535"
constexpr int kMostTypedName = 20;        // characters. One from the settings can be longer
constexpr size_t kMostRecent = 4, kMostGames = 6;
constexpr float kLeastName = 4;           // units: less of one is no name

Button button(const char* label, What what, int number = 0, std::string text = {}) { return {label, {what, number, std::move(text)}}; }

bool in_game(mod::session::State s) {
    using S = mod::session::State;
    return s == S::Hosting || s == S::Connected || s == S::Leaving;
}
constexpr int kRespawns = 3;
const char* label(run::Respawns r) { return r == run::Respawns::None ? "None" : r == run::Respawns::Strict ? "Strict" : "Relaxed"; }

Button switch_for(bool on, What what) { return button(on ? "On" : "Off", what, on ? 0 : 1); }

bool is_free(mod::session::State s) { return s == mod::session::State::Idle || s == mod::session::State::Searching; }
/// Somebody else is the host of the game that he is in.
bool is_guest(mod::session::State s) { return s == mod::session::State::Connected || s == mod::session::State::Leaving; }  // the host does not take his leave

/// Not my player: he is a guest there.
bool host_is_away(const Facts& f) {
    return f.state == mod::session::State::Connected && std::any_of(f.players.begin(), f.players.end(), [](const Facts::Player& p) { return p.host && p.silent; });
}
/// It is not the others who are away.
bool cut_off(const Facts& f) { return f.offline && f.players.size() > 1 && (f.state == mod::session::State::Hosting || host_is_away(f)) && !COOP_MUT("blames_the_others"); }
std::string minutes(double seconds) {
    const int s = int(std::ceil(seconds));
    return std::to_string(s / 60) + (s % 60 < 10 ? ":0" : ":") + std::to_string(s % 60);
}

/// He can be taken along in a few seconds.
bool is_soon(const Facts& f) { return f.run.there && is_free(f.state) && f.run.step == mod::Reunion::Step::Soon; }

std::string soon(const Facts& f) { return "You come along in " + std::to_string(int(std::ceil(f.run.seconds))) + " s"; }

std::string and_more(size_t n) { return "and " + std::to_string(n) + " more"; }

/// One of my addresses, exactly as friends have to type it. With a port it is long; then a shorter word in
/// front has to do.
std::string address_line(std::initializer_list<const char*> words, u32 address, u16 port) {
    const bool usual = port == net::kDefaultPort || COOP_MUT("port_is_not_shown");
    const std::string typed = usual ? net::address_text(address) : net::to_text({address, port});
    std::string line;
    for (const char* word : words) {
        line = word + typed;
        if (width(line, kSmallFont) <= kRoom) break;
    }
    return line;
}

std::string dots(size_t n) {
    std::string all;
    while (n-- > 0) all += kDot;
    return all;
}

/// The size at which `text` fits, if it is one that can be read.
float size_for(const std::string& text, float room, float smallest, float largest) {
    return std::clamp(0.999f * room / std::max(width(text, 1), 0.1f), smallest, largest);
}

/// What is being typed, and the place for the next sign. The more there is the smaller it is written, and at last what was typed
/// first is out of sight.
void enter(View& v, const std::string& typed, letters::Shapes shapes = letters::Shapes::Unsaid) {
    v.entry = fit_end(plain(typed + "_", shapes), kRoom, kSmallestEntryFont);  // with it in one piece: the end of an Arabic name is on its left
    v.entry_size = size_for(v.entry, kRoom, kSmallestEntryFont, kEntryFont);
}

/// The whole address behind the name: the letters get smaller for it, then the name gives way, and if nothing is left of it the
/// address stands in its place.
void show_address(Row& row, const std::string& name, const std::string& address) {
    const float room = row_room(row);
    const std::string behind = kRowBlank + address;
    row.font = size_for(name + behind, room, kSmallestFont, kSmallFont);
    row.name = width(name + behind, row.font) <= room ? name : fit(name, room - width(behind, row.font), row.font);
    row.detail = address;
    if (!name.empty() && (row.name == name || width(row.name, row.font) >= kLeastName)) return;
    row = {address, "", row.button, size_for(address, room, kSmallestFont, kSmallFont)};
}

}  // namespace

// ---- what the player does

void Model::go(Page page) {
    page_ = page;
    said_.clear();
    shown_until_ = 0;
}

void Model::say(std::string text) {
    said_ = std::move(text);
    said_until_ = now_ + kSaidFor;
}

void Model::toggle() {
    if (open_) return close();
    open_ = true;
    go(Page::Main);
}

void Model::close() {
    open_ = false;
    go(Page::Main);
}

bool Model::waits(bool menu_is_open, double now) {
    if (menu_is_open || !open_) {
        seen_at_ = now;
        return false;
    }
    // An address that was shown is hidden again now, and not in the first frame in which the menu is open.
    if (shown_until_ > 0 && now >= shown_until_ && !COOP_MUT("it_is_hidden_when_the_menu_opens")) return false;
    if (now - seen_at_ < kWaitsFor || COOP_MUT("waits_for_ever")) return true;
    close();
    return false;
}

/// Can a game begin at all? If not the player gets the answer.
bool Model::possible() {
    if (facts_.why_not.empty() || COOP_MUT("nobody_asks_why_not")) return true;
    say(facts_.why_not);
    return false;
}

/// It would cost him a score that counts. He is asked once, and then this command comes again as one of somebody who knows.
bool Model::asks_first(const Command& command) {
    if (!facts_.attempt || COOP_MUT("his_score_is_spoilt_without_a_word")) return false;
    go(Page::AskSpoil);
    spoiling_ = command;
    return true;
}

void Model::join(const std::string& address, bool asked) {
    if (facts_.own_run && !asked && !COOP_MUT("his_run_ends_without_a_word")) {
        joining_ = address;
        return go(Page::AskJoin);
    }
    if (!asked && asks_first({What::Join, 0, address})) return;
    wishes_.join(address);
    go(Page::Main);
}

const Facts::Player* Model::player(net::PeerId id) const {
    for (const Facts::Player& p : facts_.players)
        if (p.id == id) return &p;
    return nullptr;
}

void Model::type(int key) {
    if (key == Command::kDelete) {
        // Of eight dots nobody can correct the last sign, and with one key for each of them they could be counted.
        if (hides() && typed_.size() == from_before_ && !COOP_MUT("the_keys_can_be_counted")) typed_.clear();
        if (!typed_.empty()) typed_.pop_back();
    } else if (key >= 0 && key <= Command::kDot && typed_.size() < kMostTyped) {
        // Behind a whole address there is only a port, so the key with the dot writes what stands before it.
        const bool whole = std::count(typed_.begin(), typed_.end(), '.') == 3 && typed_.back() != '.' && typed_.find(':') == typed_.npos;
        typed_ += key < Command::kDot ? char('0' + key) : whole ? ':' : '.';
    }
    said_.clear();
    from_before_ = std::min(from_before_, typed_.size());
}

/// The first letter of a word is a capital by itself.
bool Model::capitals() const {
    const bool begins = typed_.empty() || typed_.back() == ' ' || COOP_MUT("every_letter_begins_a_word");
    return begins != shift_;
}

void Model::write(const std::string& letter) {
    if (characters_of(typed_) < kMostTypedName || COOP_MUT("names_without_end")) typed_ += letter;
    shift_ = false;
    said_.clear();
}

void Model::save_name() {
    const std::string name = net::clean_name(typed_, "");
    if (name.empty() && !COOP_MUT("nothing_is_a_name")) return say("A name needs at least one letter.");
    const bool kept = wishes_.rename(name);
    go(Page::Options);
    if (!kept) say("Your name cannot be saved. It counts until the game ends.");
}

/// In the options, whose page has room for the answer.
void Model::chosen(bool kept) {
    if (!kept && page_ == Page::Options && !COOP_MUT("nobody_says_that_it_is_not_kept")) say("This cannot be saved. It counts until the game ends.");
}

void Model::press(const Command& c) {
    if (!open_) return;
    const State s = facts_.state;
    switch (c.what) {
        case What::None: break;
        case What::Host:
            if (is_free(s) && possible()) {
                if (c.number != Command::kAllTheSame && asks_first({What::Host, Command::kAllTheSame, {}})) break;
                go(Page::Main);
                wishes_.host();
            }
            break;
        case What::OpenAddress:
            if (is_free(s) && possible()) {
                go(Page::Address);
                typed_ = facts_.last_host;
                // Whoever has not typed a port shall not have to delete one.
                const std::string port = ":" + std::to_string(net::kDefaultPort);
                if (typed_.ends_with(port)) typed_.resize(typed_.size() - port.size());
                from_before_ = typed_.size();
            }
            break;
        case What::OpenSearch:
            if (is_free(s) && possible()) {
                go(Page::Search);
                wishes_.search(true);
            }
            break;
        case What::OpenOptions: go(Page::Options); break;
        case What::Back: go(Page::Main); break;
        case What::Cancel:
            if (s == State::Starting || s == State::Connecting) wishes_.leave();
            break;
        case What::GiveUpHost:
            if (s == State::Reconnecting || (s == State::Connected && host_is_away(facts_))) wishes_.stop_waiting();
            break;
        case What::AskLeave:
            if (s != State::Hosting && s != State::Connected) break;
            if (facts_.players.size() > 1) go(Page::AskLeave);
            else wishes_.leave();  // alone: nobody loses anything
            break;
        case What::Leave:
            go(Page::Main);
            if (s == State::Hosting || s == State::Connected) wishes_.leave();
            break;
        case What::AskKick:
            if (s != State::Hosting || !player(net::PeerId(c.number))) break;
            go(Page::AskKick);
            kicking_ = net::PeerId(c.number);
            break;
        case What::Kick:
            go(Page::Main);
            if (s == State::Hosting && (player(net::PeerId(c.number)) || COOP_MUT("kick_whoever_was_there"))) wishes_.kick(net::PeerId(c.number));
            break;
        case What::Key:
            if (page_ == Page::Address) {
                type(c.number);
            } else if (page_ == Page::Name) {
                shift_ = c.number == Command::kShift && !shift_;
                if (c.number == Command::kDelete) drop_last(typed_);
                said_.clear();
            }
            break;
        case What::JoinAddress: {
            if (page_ != Page::Address || !is_free(s) || !possible()) break;
            const auto address = net::parse_endpoint(typed_);
            if (!address || !net::is_single_machine(*address)) {
                say("This is not an address.");
                break;
            }
            join(typed_, false);
            break;
        }
        case What::JoinGame:
        case What::Join:
            if (is_free(s) && possible()) join(c.text, c.what == What::Join);
            break;
        case What::OpenName:
            go(Page::Name);
            // One letter can be corrected without typing all of it. The name that the mod has made up is none.
            typed_ = facts_.has_a_name || COOP_MUT("a_number_is_a_name") ? facts_.my_name : "";
            if (!COOP_MUT("shift_waits_for_him")) shift_ = false;
            break;
        case What::Letter:
            if (page_ == Page::Name || COOP_MUT("letters_on_every_page")) write(c.text);
            break;
        case What::SaveName:
            if (page_ == Page::Name || COOP_MUT("save_on_every_page")) save_name();
            break;
        case What::OwnBody: chosen(wishes_.show_own_body(c.number != 0)); break;
        case What::FriendlyFire:
            if (!is_guest(s) || COOP_MUT("guests_turn_it_too")) chosen(wishes_.set_friendly_fire(c.number != 0));
            break;
        case What::Respawns:
            if ((!is_guest(s) || COOP_MUT("guests_turn_it_too")) && c.number >= 0 && c.number < kRespawns) chosen(wishes_.set_respawns(run::Respawns(c.number)));
            break;
        case What::ModAlone:
            if (facts_.alone == Facts::Alone::Never) break;
            if (c.number == 1 && asks_first({What::ModAlone, Command::kAllTheSame, {}})) break;
            if (page_ == Page::AskSpoil) go(Page::Options);
            chosen(wishes_.set_mod_alone(c.number != 0));
            break;
        case What::ScoreNote: chosen(wishes_.set_score_note(c.number != 0)); break;
        case What::Streamer: chosen(wishes_.set_streamer(c.number != 0)); break;
        case What::Show:  // everything that is hidden on this page: whoever reads an address out has covered what others see
            shown_until_ = c.number != 0 ? now_ + kShownFor : 0;
            break;
        case What::SwitchOn: wishes_.switch_on(c.text); break;
        case What::OpenRun:
            if (has_a_run_to_go_on_with()) go(Page::Run);
            break;
        case What::StopWaiting:
        case What::WaitForHost:
            if (facts_.run.there && !facts_.run.mine) wishes_.wait_for_host(c.what == What::WaitForHost);
            break;
        case What::AskGoOn:
            if (page_ == Page::Run && possible()) go(Page::AskGoOn);
            break;
        case What::GoOn:
            if (page_ == Page::AskSpoil ? c != spoiling_ : page_ != (facts_.run.mine ? Page::Run : Page::AskGoOn)) break;
            // (Alone with the run of somebody else: the question before that one has said it.)
            if (page_ == Page::Run && facts_.why_not.empty() && !facts_.own_run && !COOP_MUT("a_run_goes_on_over_his_score") && asks_first({What::GoOn, Command::kAllTheSame, {}})) break;
            go_on();
            break;
        case What::AskForget:
            if (page_ == Page::Run) go(Page::AskForget);
            break;
        case What::Forget:
            if (page_ != Page::AskForget && !COOP_MUT("forgets_without_a_question")) break;
            go(Page::Main);
            wishes_.forget_run();
            break;
        case What::GoWithout:
        case What::GoAnyway:
        case What::GoBack:
        case What::Tick: break;
    }
}

/// Its host can also have opened his game first, and whoever is with him comes along. Not while he plays one.
bool Model::has_a_run_to_go_on_with() const {
    if (!facts_.run.there) return false;
    return is_free(facts_.state) || (facts_.state == State::Hosting && facts_.run.mine && !facts_.own_run && !COOP_MUT("first_he_has_to_close_his_game"));
}

void Model::go_on() {
    if (!has_a_run_to_go_on_with()) return;
    std::string why = wishes_.go_on();
    go(Page::Main);
    if (!why.empty()) say(std::move(why));
}

// ---- what it shows

/// Others see this page too, and he has not asked for what is on it.
bool Model::hides() const { return facts_.streamer && shown_until_ == 0; }

/// An address as it stands on this page now.
std::string Model::as_read(const std::string& address) const { return !hides() ? address : dots(COOP_MUT("dots_can_be_counted") ? address.size() : kDots); }

Button Model::show_button() const { return hides() ? button("Show", What::Show, 1) : button("Hide", What::Show, 0); }

void Model::keep_page_valid() {
    const State s = facts_.state;
    const bool wrong = ((page_ == Page::Search || page_ == Page::Address) && !is_free(s)) || (page_ == Page::AskJoin && (!is_free(s) || !facts_.own_run)) ||
                       (page_ == Page::AskLeave && s != State::Hosting && s != State::Connected) ||
                       (page_ == Page::AskKick && (s != State::Hosting || !player(kicking_))) ||
                       ((page_ == Page::Run || page_ == Page::AskGoOn || page_ == Page::AskForget) && !has_a_run_to_go_on_with()) ||
                       (page_ == Page::AskSpoil && (!facts_.attempt || (spoiling_.what != What::ModAlone && !is_free(s) && !COOP_MUT("the_question_outlives_its_answer")) ||
                                                    (spoiling_.what == What::GoOn && !has_a_run_to_go_on_with())));
    if (wrong) go(Page::Main);
    if (s == State::Searching && !(open_ && page_ == Page::Search) && !COOP_MUT("search_goes_on")) wishes_.search(false);
    if (now_ >= said_until_) said_.clear();
}

void Model::keep_round_trips() {
    if (now_ - round_trips_at_ < kRoundTripsEvery) {
        for (const Facts::Player& p : facts_.players)  // somebody new does not wait
            if (int& shown = round_trips_[p.id & 3]; shown == 0) shown = int(std::lround(p.round_trip * 1000));
        return;
    }
    round_trips_at_ = now_;
    std::fill(std::begin(round_trips_), std::end(round_trips_), 0);
    for (const Facts::Player& p : facts_.players) round_trips_[p.id & 3] = int(std::lround(p.round_trip * 1000));
}

bool Model::update(const Facts& facts, double now) {
    facts_ = facts;
    now_ = now;
    if (now_ >= shown_until_ && !COOP_MUT("what_he_has_shown_stays")) shown_until_ = 0;
    keep_page_valid();
    keep_round_trips();
    View next = open_ ? draw() : View();
    if (next == view_) return false;
    view_ = std::move(next);
    return true;
}

View Model::draw() const {
    View v;
    v.open = true;
    switch (page_) {
        case Page::Main: draw_main(v); break;
        case Page::Search: draw_search(v); break;
        case Page::Address: draw_address(v); break;
        case Page::Options: draw_options(v); break;
        case Page::Name: draw_name(v); break;
        case Page::Run: draw_run(v); break;
        case Page::AskLeave:
        case Page::AskKick:
        case Page::AskJoin:
        case Page::AskGoOn:
        case Page::AskForget:
        case Page::AskSpoil: draw_question(v); break;
    }
    if (!said_.empty()) v.title = said_;
    v.title = wrap(plain(v.title), kRoom, kTitleFont, kMostTitleLines);
    if (page_ == Page::Main && is_free(facts_.state) && !is_soon(facts_)) add_recent(v);
    if (page_ == Page::Options) add_stopped(v);
    // Whatever is too much goes from the end of the small lines: the least important one stands last. (Nobody else has room in a game that is so full.)
    const auto too_high = [&] { return height(v) > kPanelHeight && !COOP_MUT("panel_without_limit"); };
    const auto last_line = [&] { return v.info.rfind('\n') + 1; };  // from there on; npos + 1 is 0
    const auto drop_a_line = [&] { v.info.resize(std::max(last_line(), size_t(1)) - 1); };
    if (too_high() && !v.hidden.empty()) {
        // My own addresses are rows below those lines now. What is off gives way before them, as where nothing is hidden.
        v.row_height = kTightRowHeight;
        if (too_high() && std::string_view(v.info).substr(last_line()).starts_with(kIsOff) && !COOP_MUT("what_is_off_stays_and_the_address_goes")) drop_a_line();
        while (too_high() && !v.hidden.empty()) v.hidden.pop_back();
    }
    while (too_high() && !v.info.empty()) drop_a_line();
    return v;
}

std::string Model::status() const {
    const auto host = std::find_if(facts_.players.begin(), facts_.players.end(), [](const Facts::Player& p) { return p.host; });
    switch (facts_.state) {
        case State::Idle:
        case State::Searching: return facts_.problem.empty() ? "Not connected" : facts_.problem;
        case State::Starting: return "Opening the game";
        case State::Hosting: return cut_off(facts_) ? "You have no network" : facts_.players.size() < 2 ? "Your game is open" : "Your game";
        case State::Connecting: return "Asking " + (facts_.streamer && !COOP_MUT("the_one_he_asks_is_read") ? "the host" : facts_.target);
        case State::Connected:
            if (host == facts_.players.end()) return "Connected";
            return cut_off(facts_) ? "You have no network" : host->silent ? plain(host->name) + " is away" : "The game of " + plain(host->name);
        case State::Leaving: return "Leaving";
        case State::Reconnecting: return "The host is lost";
    }
    return "";
}

void Model::add_players(View& v) const {
    if (facts_.players.empty()) return;
    v.heading = "Players, " + std::to_string(facts_.players.size()) + " of " + std::to_string(facts_.most_players);
    for (const Facts::Player& p : facts_.players) {
        if (v.rows.size() >= size_t(kMostRows)) break;
        Row row;
        row.name = plain(p.name);
        auto add = [&](const std::string& text) { row.detail += (row.detail.empty() ? "" : ", ") + text; };
        if (p.host) add("host");
        if (p.me) add("you");
        if (p.silent) add("away");
        else if (p.watching && !COOP_MUT("nobody_reads_who_watches")) add("watching");
        else if (const int ms = round_trips_[p.id & 3]; !p.me && ms > 0) add(std::to_string(ms) + " ms");
        if (facts_.state == State::Hosting && !p.me) row.button = button("Kick", What::AskKick, p.id);
        v.rows.push_back(std::move(row));
    }
}

/// Names give way to what stands behind them.
void fit_rows(View& v) {
    for (Row& row : v.rows) {
        const std::string behind = row.detail.empty() ? "" : kRowBlank + row.detail;
        row.name = fit(row.name, row_room(row) - width(behind, row.font), row.font);
    }
}

/// As many as there is room for: everything above them is more important.
void Model::add_recent(View& v) const {
    size_t n = std::min(facts_.recent.size(), kMostRecent);
    if (n == 0) return;
    // This machine can be without an address of its own that has a "Show" beside it.
    const bool needs_a_button = facts_.streamer && v.hidden.empty() && !COOP_MUT("dots_without_a_button");
    if (needs_a_button) v.hidden.push_back({kStreamer, "", show_button()});
    v.heading = "Recent";
    v.row_height = kTightRowHeight;
    v.rows.resize(1);
    const float left = kPanelHeight - height(v);
    if (!COOP_MUT("panel_without_limit")) n = left < 0 ? 0 : std::min(n, 1 + size_t(left / (kTightRowHeight + kRowLine)));
    v.rows.clear();
    if (n == 0) {
        if (needs_a_button) v.hidden.clear();
        return v.heading.clear();
    }
    for (size_t i = 0; i < n; i++) {
        const auto& [name, address] = facts_.recent[i];
        Row row{"", "", button("Join", What::JoinGame, 0, address)};
        row.name = fit(plain(name), row_room(row), kSmallFont);
        v.rows.push_back(std::move(row));
    }
    // Beside a name that is not cut there can be room for the address. Where two look the same it has to be there.
    const std::vector<Row> rows = v.rows;
    for (size_t i = 0; i < n; i++) {
        const std::string& name = facts_.recent[i].name;
        const std::string address = COOP_MUT("the_list_is_read") ? facts_.recent[i].address : as_read(facts_.recent[i].address);
        // Whose shapes they are said to have makes no difference that one can rely on.
        const auto alike = std::count_if(rows.begin(), rows.end(), [&](const Row& r) { return letters::as_written(r.name) == letters::as_written(rows[i].name); });
        const bool fits = width(plain(name) + kRowBlank + address, kSmallFont) <= row_room(rows[i]);
        if (fits || name.empty() || (alike > 1 && !COOP_MUT("rows_look_the_same"))) show_address(v.rows[i], plain(name), address);
    }
}

void Model::draw_main(View& v) const {
    const State s = facts_.state;
    v.title = status();
    std::vector<std::string> info;
    if (is_soon(facts_) && !COOP_MUT("nothing_stops_it")) {
        draw_run(v);
        v.foot = {button("Options", What::OpenOptions)};
        return;
    }
    if (is_free(s)) {
        v.buttons = {button("Host", What::Host), button("Join by address", What::OpenAddress), button("Search", What::OpenSearch)};
        if (has_a_run_to_go_on_with()) v.buttons.push_back(button("Your run", What::OpenRun));
    } else if (in_game(s)) {
        const bool waits = host_is_away(facts_) && !COOP_MUT("nobody_says_that_he_waits");
        if (waits) v.buttons = {button("Stop waiting", What::GiveUpHost)};
        else if (s != State::Leaving) v.buttons = {button("Leave", What::AskLeave)};
        if (has_a_run_to_go_on_with()) v.buttons.push_back(button("Your run", What::OpenRun));
        add_players(v);
        fit_rows(v);
        const std::string how_long = "You wait " + minutes(facts_.seconds_left) + " more. Everything of the host's stands still.";
        const std::string wait_for_him = "The others wait for you, 5 minutes at most.";
        v.info = wrap(waits ? how_long : cut_off(facts_) ? wait_for_him : plain(facts_.doing), kRoom, kSmallFont, 2);  // the only line that says what he waits for
    } else {
        v.buttons = {s == State::Reconnecting ? button("Stop waiting", What::GiveUpHost) : button("Cancel", What::Cancel)};
        if (s == State::Reconnecting) info.push_back("Trying to get back in, " + std::to_string(int(std::ceil(facts_.seconds_left))) + " s");
    }
    if (!in_game(s) && !facts_.doing.empty()) v.info = wrap(plain(facts_.doing), kRoom, kSmallFont, 2);
    if (is_free(s) || s == State::Hosting) {
        // Friends type this. One of each kind; the first is the better one.
        const auto& mine = facts_.my_addresses;
        const auto near = std::find_if(mine.begin(), mine.end(), [](u32 a) { return !is_tailscale(a); });
        const auto far = std::find_if(mine.begin(), mine.end(), is_tailscale);
        const auto hide = [&](std::initializer_list<const char*> names, u32 address) {
            Row row;
            for (const char* name : names) {
                row = {"", "", show_button()};
                show_address(row, name, as_read(address_line({""}, address, facts_.my_port)));
                if (row.name == name) break;
            }
            v.hidden.push_back(std::move(row));
        };
        if (near == mine.end()) info.push_back("No Wi-Fi");
        else if (facts_.streamer) hide({"Wi-Fi"}, *near);  // "My address" leaves no room for one
        else info.push_back(address_line({"My address ", "Wi-Fi ", ""}, *near, facts_.my_port));
        if (far != mine.end() && facts_.streamer) hide({"Tailscale", "VPN"}, *far);
        else if (far != mine.end()) info.push_back(address_line({"Tailscale ", "VPN ", ""}, *far, facts_.my_port));
    }
    if (!facts_.stopped.empty()) {
        std::string names;
        for (const Facts::Stopped& f : facts_.stopped) names += (names.empty() ? "" : ", ") + f.name;
        info.push_back(kIsOff + names);
    }
    for (const std::string& line : info) {
        if (lines_of(v.info) >= kMostInfoLines) break;
        v.info += (v.info.empty() ? "" : "\n") + fit(plain(line), kRoom, kSmallFont);
    }
    v.foot = {button("Options", What::OpenOptions)};
}

void Model::draw_search(View& v) const {
    v.title = facts_.problem.empty() ? "Games near you" : facts_.problem;
    for (const Facts::Game& g : facts_.games) {
        if (v.rows.size() >= kMostGames) break;
        Row row;
        row.name = plain(g.name);
        if (!g.compatible) {
            // Whoever searches is the only one who hears of it, and has to know which of the two needs another one.
            const std::string differs = plain(g.differs);
            const bool said = !differs.empty() && width(kRowBlank + differs, kSmallestFont) + kLeastName <= row_room(row) && !COOP_MUT("nobody_says_which_version");
            row.detail = said ? differs : "other version";
            if (said) row.font = size_for(row.name + kRowBlank + differs, row_room(row), kSmallestFont, kSmallFont);
        } else {
            row.detail = g.has_room ? std::to_string(g.players) + " of " + std::to_string(g.most_players) : "full";
            // Also when it is full: whoever has crashed still counts as one of the four, and gets his place back
            // at once. Everybody else hears from the host that it is full.
            if (g.has_room || !COOP_MUT("full_has_no_way_in")) row.button = button("Join", What::JoinGame, 0, g.address);
        }
        v.rows.push_back(std::move(row));
    }
    fit_rows(v);
    if (facts_.problem.empty()) v.background = "searching";
    v.foot = {button("Back", What::Back)};
}

void Model::draw_address(View& v) const {
    v.title = "Address of the host";
    if (facts_.streamer) v.rows = {{kStreamer, "", show_button()}};
    // A dot for each key that he has pressed. What stands there from the last time is as long as every other one, also when he has corrected its end.
    enter(v, !hides() ? typed_ : dots((from_before_ > 0 ? kDots : 0) + typed_.size() - from_before_));
    v.keys = View::Keys::Numbers;
    v.foot = {button("Join", What::JoinAddress), button("Back", What::Back)};
}

/// Features that are off, and behind them those that have crashed and are on. As many as there is room for: everything above them has to be
/// read, but for the words about "Mod when alone": what can be turned on again goes before them.
void Model::add_stopped(View& v) const {
    const auto& off = facts_.stopped;
    std::vector<Row> all;
    for (const Facts::Stopped& f : off) all.push_back({plain(f.name), plain(f.why), f.can_return ? button("Turn on", What::SwitchOn, 0, f.name) : Button()});
    for (const std::string& name : facts_.crashed) all.push_back({plain(name), "crashed, still on", {}});
    const std::vector<Row> above = v.rows;
    const size_t most = std::min(all.size(), size_t(kMostRows) - above.size());
    for (size_t room = most;; room--) {
        v.rows = above;
        v.rows.insert(v.rows.end(), all.begin(), all.begin() + ptrdiff_t(room));
        v.background = off.size() > room ? and_more(off.size() - room) + " switched off" : "";
        if (height(v) > kPanelHeight && !v.info.empty()) v.info.clear();
        if (room == 0 || height(v) <= kPanelHeight) break;
    }
    fit_rows(v);
}

void Model::draw_name(View& v) const {
    v.title = "Your name";
    v.title_lines = COOP_MUT("keys_move_under_his_finger") ? 1 : 2;  // for the answer
    enter(v, typed_, COOP_MUT("the_page_shows_other_shapes") ? letters::Shapes::Unsaid : letters::still_said(typed_, facts_.my_shapes));  // as everybody will see it (Mod::rename)
    v.keys = View::Keys::Letters;
    v.capitals = capitals();
    v.foot = {button("Save", What::SaveName), button("Back", What::OpenOptions)};
}

/// The host's for everybody, and a guest reads them.
void Model::add_rules(View& v) const {
    const auto& [fire, respawns, respawns_here] = facts_.rules;
    const bool guest = is_guest(facts_.state), later = respawns != respawns_here && !COOP_MUT("nobody_reads_from_when_on");
    const std::string how = run::word_for(respawns);
    Row on{"Friendly fire", "", switch_for(fire, What::FriendlyFire)};
    Row back{"Respawns", later ? "next level" : "", button(label(respawns), What::Respawns, (int(respawns) + 1) % kRespawns)};
    if (guest) {
        on = {"Friendly fire", fire ? "on, by the host" : "off, by the host", {}};
        back = {"Respawns", later ? "next level: " + how : how + ", by the host", {}};
    }
    back.font = size_for(back.name + kRowBlank + back.detail, row_room(back), kSmallestFont, kSmallFont);
    v.rows.push_back(std::move(on));
    v.rows.push_back(std::move(back));
}

void Model::draw_options(View& v) const {
    v.title = "Options";
    v.row_height = kTightRowHeight;
    v.rows.push_back({"Show my body", "", switch_for(facts_.own_body, What::OwnBody)});
    add_rules(v);
    const bool alone = facts_.alone == Facts::Alone::On, never = facts_.alone == Facts::Alone::Never;
    v.rows.push_back(never ? Row{"Mod when alone", "not possible", {}} : Row{"Mod when alone", "", switch_for(alone, What::ModAlone)});
    v.rows.push_back({"Leaderboard note", "", switch_for(facts_.score_note, What::ScoreNote)});
    v.rows.push_back({kStreamer, "", switch_for(facts_.streamer, What::Streamer)});
    if (!alone)
        v.info = wrap(facts_.alone == Facts::Alone::Later ? "From the next scene on the mod is off while you are alone." : "While you are alone this is the game as the store sells it.",
                      kRoom, kSmallFont, 2);
    fit_rows(v);
    // Here it is the name that stands behind.
    Row name{"Name", "", button("Change", What::OpenName)};
    name.detail = fit(plain(facts_.my_name, facts_.my_shapes), row_room(name) - width(name.name + kRowBlank, kSmallFont), kSmallFont);
    v.rows.insert(v.rows.begin(), std::move(name));
    v.foot = {button("Back", What::Back)};
}

void Model::draw_run(View& v) const {
    using Step = mod::Reunion::Step;
    const Facts::Run& run = facts_.run;
    const std::string with = plain(run.with), name = with.empty() ? "the host" : with;
    v.foot = {button("Back", What::Back)};
    if (is_soon(facts_)) {
        v.title = soon(facts_);
        v.info = wrap("The seconds stand still while you look here, for half a minute.", kRoom, kSmallFont, 2);
        v.buttons = {button("Stop", What::StopWaiting)};
        return;
    }
    v.title = with.empty() ? "Your run" : "Your run with " + fit(with, kRoom, kTitleFont);
    std::string next = plain(run.place);
    if (run.players > 1) next += (next.empty() ? "For " : ", for ") + std::to_string(run.players);
    if (!next.empty()) v.info = fit("Next: " + next, kRoom, kSmallFont);
    const auto line = [&](const std::string& text) { v.info += (v.info.empty() ? "" : "\n") + wrap(text, kRoom, kSmallFont, 2); };
    if (run.mine) {
        if (run.can_go_on) v.buttons.push_back(button("Go on", What::GoOn));
    } else {
        switch (run.step) {
            case Step::Elsewhere: line(fit(name, kRoom / 2, kSmallFont) + " is there, but not in this run."); break;
            case Step::OtherVersion: line(fit(name, kRoom / 2, kSmallFont) + " has another version."); break;
            case Step::Full: line("There is no room for you at the moment."); break;
            case Step::Looking: line("Waiting for " + fit(name, kRoom / 2, kSmallFont)); break;
            case Step::Resting: line(facts_.attempt && (facts_.why_not.empty() || COOP_MUT("his_score_is_every_reason")) ? "Nobody takes you along while your score counts here." : "You cannot join at the moment."); break;
            case Step::Stopped: line("Nobody takes you along."); break;
            default: break;
        }
        const std::string wait = "Wait for ";
        if (run.step == Step::Stopped)
            v.buttons.push_back({wait + fit(name, kButtonWidth - 2 * kLabelMargin - width(wait, kButtonFont), kButtonFont), {What::WaitForHost, 0, {}}});
        else
            v.buttons.push_back(button("Stop waiting", What::StopWaiting));
        if (run.can_go_on) v.buttons.push_back(button("Go on alone", What::AskGoOn));  // beside these words no name has room
    }
    v.buttons.push_back(button("Forget it", What::AskForget));
}

void Model::draw_question(View& v) const {
    if (page_ == Page::AskKick) {
        const Facts::Player* p = player(kicking_);
        v.title = "Kick " + (p ? fit(plain(p->name), kRoom, kTitleFont) : "") + "?";
        v.info = "There is no way back in.";
        v.buttons = {button("Kick", What::Kick, kicking_), button("No", What::Back)};
    } else if (page_ == Page::AskJoin) {
        v.title = "Give up your own run?";
        // Alone the game says it before he goes home by the menu. (Whether it comes to that nobody knows before the host has answered: Journey::costs_him_all.) What he has in the run of the day is lent.
        v.info = facts_.attempt ? "It ends when you join, and no score of it counts." : "It ends when you join, and you may lose what you carry.";
        v.info = wrap(v.info, kRoom, kSmallFont, 2);
        v.buttons = {button("Join", What::Join, 0, joining_), button("Stay", What::Back)};
    } else if (page_ == Page::AskGoOn) {
        v.title = "Go on without " + (facts_.run.with.empty() ? "the host" : fit(plain(facts_.run.with), kRoom, kTitleFont)) + "?";
        v.info = wrap("It is a run of your own then, and nobody takes you along any more.", kRoom, kSmallFont, 3);
        if (facts_.attempt && !facts_.own_run) v.info += "\nYour score here will not count.";
        v.buttons = {button("Go on", What::GoOn), button("No", What::OpenRun)};
    } else if (page_ == Page::AskForget) {
        v.title = "Forget this run?";
        v.info = facts_.run.mine ? "You cannot go on with it then." : "Nobody takes you along then.";
        v.buttons = {button("Forget it", What::Forget), button("No", What::OpenRun)};
    } else if (page_ == Page::AskSpoil) {
        const What what = spoiling_.what;
        const char* const all_the_same = what == What::ModAlone ? "Turn it on" : what == What::Host ? "Host all the same" : what == What::GoOn ? "Go on all the same" : "Join all the same";
        v.title = "Your score will not count any more";
        v.info = wrap("Only what you do alone and without the co-op mod is sent to the leaderboard.", kRoom, kSmallFont, 3);
        v.buttons = {{all_the_same, spoiling_}, button("Back", what == What::ModAlone ? What::OpenOptions : what == What::GoOn ? What::OpenRun : What::Back)};
    } else {
        const bool host = facts_.state == State::Hosting;
        v.title = host ? "End the game for everybody?" : "Leave the game?";
        v.buttons = {button(host ? "End it" : "Leave", What::Leave), button("Stay", What::Back)};
    }
}

}  // namespace coop::panel
