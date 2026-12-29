#include "mod/reunion.hpp"

#include <algorithm>
#include <utility>

#include "base/log.hpp"
#include "base/mutation.hpp"
#include "net/names.hpp"

namespace coop::mod {

using net::short_name;

namespace {

constexpr double kLongestStep = 0.25;  // more between two frames: this machine stood still

std::string another_version(const net::FoundHost& host, const std::string& name, const net::Identity& me) {
    if (host.game_build != me.game_build) return name + " has version " + std::to_string(host.game_build) + " of the game, you have " + std::to_string(me.game_build) + ".";
    if (host.version != me.version) return name + " has mod " + host.version + ", you have " + me.version + ". Use the same version.";
    return name + " has another build of mod " + me.version + ", or other game content.";
}

const char* name_of(Reunion::Step s) {
    constexpr const char* names[] = {"none", "stopped", "resting", "looking", "the host is elsewhere", "another version", "full", "soon", "on the way"};
    return names[size_t(s)];
}

}  // namespace

void Reunion::rest(Step step) {
    if (step != step_) COOP_INFO("reunion: %s, was %s", name_of(step), name_of(step_));
    step_ = step;
    left_ = 0;
    if (step != Step::None && step != Step::Stopped && step != Step::Resting && step != Step::Joining) return;
    search_.reset();
}

/// Once. Asked before the sentence is put together: he can wait for hours.
bool Reunion::is_news(News news) { return !std::exchange(told_[size_t(news)], true) || COOP_MUT("tells_it_again_and_again"); }

void Reunion::stop() {
    if (run_ == 0) return;
    stopped_ = true;
    rest(Step::Stopped);
}

void Reunion::start_again() {
    stopped_ = false;
    tries_ = 0;
    look_at_him_ = 0;
}

void Reunion::over(const Ending& ending, bool his) {
    const bool ours = std::exchange(on_the_way_, false);
    // (Of his own games only one counts: that in which he has hosted on in this run, after its host was lost.)
    if (run_ == 0 || (!ending.guest && (ending.run != run_ || COOP_MUT("only_a_guest_leaves")))) return;
    using How = Ending::How;
    switch (ending.how) {
        case How::ByPlayer:
            if (!COOP_MUT("fetched_after_he_has_left")) stopped_ = true;
            break;
        case How::Kicked:
            if (ours || his || COOP_MUT("thrown_out_by_anybody")) port_.forget_that_run();
            break;
        case How::Refused:
            if (ours) stopped_ = true;
            break;
        case How::Waiting:
        case How::Other:
            if (ours && ending.lasted < kLongEnough && ++tries_ >= kTries && !COOP_MUT("tries_for_ever")) {
                COOP_WARN("reunion: it has led nowhere %d times", tries_);
                stopped_ = true;
            }
            break;
    }
}

void Reunion::update(double now, bool idle) {
    clock_ += started_ ? std::clamp(now - now_, 0.0, kLongestStep) : 0;
    now_ = now;
    started_ = true;

    const Note* note = port_.run_to_come_back_to();
    if (!note) {
        run_ = 0;
        return rest(Step::None);
    }
    if (note->run != run_) {
        // Another one: whatever he has said about the last one does not count for it.
        run_ = note->run;
        stopped_ = false;
        tries_ = 0;
        std::fill(std::begin(told_), std::end(told_), false);
    }
    if (step_ != Step::Soon) {  // then it is what the one who has answered calls himself
        // In every frame, so without a name of its own on the way.
        host_.text = note->names.empty() ? std::string_view("The host") : std::string_view(note->names[0]);
        host_.shapes = note->names.empty() || note->shapes.empty() ? letters::Shapes::Unsaid : note->shapes[0];
    }
    if (!idle) return rest(on_the_way_ ? Step::Joining : Step::Resting);
    on_the_way_ = false;
    if (stopped_) return rest(Step::Stopped);
    if (clock_ >= look_at_him_ || step_ == Step::Soon) {
        look_at_him_ = clock_ + kLookAtHimEvery;
        free_ = port_.is_free();
    }
    if (!free_) return rest(Step::Resting);
    look(*note);
}

void Reunion::look(const Note& note) {
    if (!search_) {
        net::SearchConfig c = port_.search_config();
        c.run = note.run;
        c.also = note.addresses;
        for (const net::Endpoint& e : note.addresses)
            if (std::find(c.ports.begin(), c.ports.end(), e.port) == c.ports.end()) c.ports.push_back(e.port);
        c.one_by_one = false;
        c.ask_every = kAskEvery;
        c.forget_after = kForgetAfter;
        search_ = net::LanSearch::start(port_.open_search_socket(), c);
        if (!search_) return rest(Step::Resting);  // no network at the moment
        networks_at_ = clock_ + kNetworksEvery;
        looking_since_ = clock_;
        rest(Step::Looking);
    }
    if (clock_ >= networks_at_) {
        networks_at_ = clock_ + kNetworksEvery;
        search_->set_networks(port_.search_config().networks);
    }
    search_->update(now_);

    // Whoever plays this run is the host of it. If two do, one of them goes on alone with a copy: then the one who was asked before.
    const auto known = [&](const net::FoundHost& h) { return std::find(note.addresses.begin(), note.addresses.end(), h.address) != note.addresses.end(); };
    const net::FoundHost *his = nullptr, *other = nullptr;
    for (const net::FoundHost& h : search_->hosts()) {
        if (h.run == net::RunThere::Here && h.compatible) {
            if (!his || (known(h) && !known(*his) && !COOP_MUT("whoever_answers_first"))) his = &h;
        } else if (known(h) || h.run == net::RunThere::Here) {
            other = &h;
        }
    }
    if (his && his->has_room) return count_down(*his);
    if (his) other = his;
    if (!other) {
        rest(Step::Looking);
        if (clock_ - looking_since_ >= kAlone && is_news(News::Waits)) port_.tell("You come along as soon as " + short_name(host_) + " goes on with your run.");
        return;
    }
    if (!other->compatible) {
        rest(Step::OtherVersion);
        if (is_news(News::OtherVersion)) port_.tell(another_version(*other, short_name(other->called()), port_.identity()));
    } else if (other == his) {
        rest(Step::Full);
        if (is_news(News::Full)) port_.tell(short_name(other->called()) + " goes on with your run, but there is no room.");
    } else {
        rest(Step::Elsewhere);
        if (is_news(News::Elsewhere)) port_.tell(short_name(other->called()) + " is there, but not in your run.");
    }
}

void Reunion::count_down(const net::FoundHost& host) {
    if (step_ != Step::Soon) {
        rest(Step::Soon);
        host_ = host.called();
        left_ = kNotice;
        message_left_ = kMessageWaits;
        panel_left_ = kPanelIsOpen;
        if (!COOP_MUT("the_notice_is_no_notice")) port_.tell(short_name(host_) + " goes on with your run. You come along in 5 seconds.");
        before_ = clock_;
        just_told_ = true;
        return;
    }
    const double passed = clock_ - std::exchange(before_, clock_);
    // What waits to be shown is known only a frame later.
    if (std::exchange(just_told_, false)) return;
    if (message_waits_ && message_left_ > 0 && !COOP_MUT("the_seconds_do_not_wait_for_the_message")) return void(message_left_ -= passed);
    if (panel_open_ && panel_left_ > 0 && !COOP_MUT("the_seconds_go_on_behind_the_panel")) return void(panel_left_ -= passed);
    left_ -= passed;
    if (left_ > 0 && !COOP_MUT("the_notice_is_no_notice")) return;
    const net::Endpoint to = host.address;
    rest(Step::Joining);
    on_the_way_ = true;
    if (!port_.come_along(to, run_)) over({Ending::How::Other, true}, false);
}

}  // namespace coop::mod
