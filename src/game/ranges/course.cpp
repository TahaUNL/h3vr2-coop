#include "game/ranges/course.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <utility>

#include "base/log.hpp"
#include "base/mutation.hpp"
#include "game/applying.hpp"

namespace coop::ranges {

using Phase = Course::Phase;

namespace {

constexpr u8 bit(int n) { return u8(1u << n); }
bool over(Phase p) { return p == Phase::Completed || p == Phase::Failed; }
bool goes_on(Phase p) { return p == Phase::Running || p == Phase::Ending; }
/// After "Retry" in the middle the judge still goes on with the attempt before, although the barrier is up again.
bool runs(const Standing& s) { return COOP_MUT("runs_by_the_judges_word") ? s.judged : s.running; }

/// Posts with a hand of my player on them.
u8 hands_on(CoursePort& port, int posts) {
    u8 on = 0;
    for (int i = 0; i < posts; i++)
        if (port.hand_on(i)) on |= bit(i);
    return on;
}
/// Those that he holds. A dead one holds nothing any more, although his hand stays shut until he is back.
u8 alive(CoursePort& port, u8 held) { return held && port.body() == Body::Dead && !COOP_MUT("the_dead_hold_on") ? u8(0) : held; }

}  // namespace

std::string words(const Course& c) {
    if (c.phase != Phase::Completed) return "Failed.";
    // As the game does it; below zero counts as zero.
    const double factor = c.elapsed > 0 ? std::max(double(c.points) / double(c.elapsed), 0.0) : 0.0;
    char text[112];
    std::snprintf(text, sizeof text, "%s: %d %s in %.1f seconds, hit factor %.2f.", medal_name(c.medal), int(c.points), int(c.points) == 1 ? "point" : "points", double(c.elapsed), factor);
    return text;
}

// ---- what is laid out

std::optional<TableTop> top_of_box(const Pose& box, Vec3 half) {
    const Vec3 along[3] = {box.q * Vec3{1, 0, 0}, box.q * Vec3{0, 1, 0}, box.q * Vec3{0, 0, 1}};
    const float size[3] = {half.x, half.y, half.z};
    for (int up = 0; up < 3; up++) {
        if (std::fabs(along[up].y) < 0.99f || (up != 1 && COOP_MUT("tables_stand_on_their_feet"))) continue;
        const int z = (up + 1) % 3, x = (up + 2) % 3;
        return TableTop{{box.p + Vec3{0, size[up], 0}, yaw_towards(along[z])}, size[x], size[z]};
    }
    return std::nullopt;
}

Vec3 beside(const Lying& stock, const TableTop* table, std::span<const Lying> taken, const std::function<bool(Vec3)>& free) {
    constexpr float kGrid = 0.025f, kLevel = 0.25f, kHigher = 0.12f;
    const auto apart = [&](Vec3 at, float room) {
        return COOP_MUT("two_in_one_place") || std::none_of(taken.begin(), taken.end(), [&](const Lying& t) {
            return std::fabs(t.at.y - at.y) < kLevel && at.x + stock.left < t.at.x + t.right + room && t.at.x + t.left < at.x + stock.right + room && at.z + stock.back < t.at.z + t.front + room &&
                   t.at.z + t.back < at.z + stock.front + room;
        });
    };
    if (table) {
        const Pose from_above = inverse(table->middle);
        // How far it reaches over the edges with its corners. A long gun does that where the game puts it, and no further.
        const auto over = [&](Vec3 at) {
            Vec3 most{};
            for (const float x : {stock.left, stock.right})
                for (const float z : {stock.back, stock.front}) {
                    const Vec3 corner = from_above.point(at + Vec3{x, 0, z});
                    most = {std::max(most.x, std::fabs(corner.x) - table->half_x), 0, std::max(most.z, std::fabs(corner.z) - table->half_z)};
                }
            return most;
        };
        const Vec3 allowed = over(stock.at);
        const int reach = int(2 * std::max(table->half_x, table->half_z) / kGrid);
        std::vector<std::pair<int, Vec3>> places;
        for (int x = -reach; x <= reach; x++)
            for (int z = -reach; z <= reach; z++) {
                const Vec3 at = stock.at + Vec3{float(x) * kGrid, 0, float(z) * kGrid}, beyond = over(at);
                if (beyond.x < allowed.x + 1e-3f && beyond.z < allowed.z + 1e-3f) places.emplace_back(x * x + z * z, at);
            }
        std::stable_sort(places.begin(), places.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        for (const float room : {0.08f, 0.05f, 0.03f, 0.015f})
            for (const auto& [far, at] : places)
                if (apart(at, room) && (!free || free(at))) return at;
    }
    Vec3 above = stock.at;
    do above.y += kHigher;
    while (std::any_of(taken.begin(), taken.end(), [&](const Lying& t) { return distance(above, t.at) < kHigher * 0.9f; }));
    return above;
}

// ---- posts

void Shutters::shut(CoursePort& port, int count) {
    for (int i = 0; i < count; i++) port.shutter(i, false);
    open_ = held_ = 0;
    doubt_ = false;
}

void Shutters::look(CoursePort& port, int count, u8 held, u8 wanted) {
    if (COOP_MUT("posts_are_ones_own")) wanted = held;
    for (int i = 0; i < count; i++) {
        const bool open = (wanted & bit(i)) != 0;
        // When my hand goes the game shuts it, whoever else has his on the post.
        const bool gone = (held_ & bit(i)) && !(held & bit(i));
        if (open != ((open_ & bit(i)) != 0) || (gone && open) || doubt_) port.shutter(i, open);
        open_ = u8(open ? open_ | bit(i) : open_ & ~bit(i));
    }
    held_ = held;
    doubt_ = false;
}

// ---- host

void CourseHost::forget() {
    // The numbers go on, so that nobody takes the next one for one that he has seen.
    const u32 number = state_.number;
    state_ = {};
    state_.number = number;
    made_ = 0;
    news_ = fresh_ = has_result_ = false;
    far_since_ = ends_at_ = -1;
    targets_.clear();
    hands_ = {};
}

void CourseHost::take_over(u32 number) {
    state_.number = std::max(state_.number, number);
    news_ = fresh_ = true;
}

void CourseHost::ended(const Result& result) {
    if (!goes_on(state_.phase)) return;
    result_ = result;
    has_result_ = true;
}

/// What the others have hit is on its way for a moment, and lies at theirs already. A button that did not wait for it would put it up again before
/// their eyes, and their shots would count for nothing.
bool CourseHost::may_end() {
    if (!goes_on(state_.phase) || ending_ || !heard_ || COOP_MUT("the_button_does_not_wait")) return true;
    if (ends_at_ < 0) {
        ends_at_ = now_ + kLastWords;
        state_.phase = Phase::Ending;
        news_ = true;
    }
    return false;
}

void CourseHost::end_now() {
    if (std::exchange(ends_at_, -1) < 0) return;
    ending_ = true;
    {
        // His game keeps the result, whoever has pressed the button.
        const game::Applying his(game::Applying::Credit::LocalPlayer);
        port_.end_course();
    }
    ending_ = false;
}

/// It loses a little with every long frame, and all of the time in which nobody has this headset on.
void CourseHost::watch_the_clock(const Standing& now) {
    if (clock_.at >= 0 && now_ - clock_.at - double(now.elapsed - clock_.elapsed) > kStoodStill) stood_still_ = {clock_.at, now_, clock_.elapsed};
    // Before the game's scripts it still shows what it has shown behind them in the frame before.
    if (clock_.at < 0 || now.elapsed != clock_.elapsed) clock_ = {now_, now.elapsed};
}

/// What it has shown then. The word of a shot is later than the shot.
float CourseHost::on_the_clock(double then, const Standing& now) {
    if (then >= stood_still_.to || COOP_MUT("shots_are_free_while_he_is_away")) return std::clamp(clock_.elapsed - (COOP_MUT("a_shot_is_as_late_as_its_word") ? 0 : float(clock_.at - then)), 0.0f, now.elapsed);
    // The others have shot along meanwhile. That has taken them as long as it takes when he looks on, so his clock comes after.
    const float at = std::max(stood_still_.elapsed + float(then - stood_still_.from), 0.0f);
    if (at > now.elapsed) port_.put_clock(at);
    return at;
}

void CourseHost::begin(const Standing& now) {
    const u32 number = state_.number + 1;
    state_ = {};
    state_.number = number;
    // Nobody has seen how it has ended when it is over already: it was so before the others came.
    state_.phase = runs(now) ? Phase::Running : now.barrier ? Phase::Ready : Phase::Dropped;
    state_.course = port_.course();
    state_.mode = now.mode;
    made_ = now.made;
    news_ = fresh_ = true;
    far_since_ = ends_at_ = -1;
    clock_ = {};
    stood_still_ = {};
    hands_ = {};
    // Else it stands as before, and this feature was only switched off for a while.
    if (!now.laid_out || COOP_MUT("everybody_gets_it_again")) laid_out_ = 0;
    targets_.set_course(port_.course_targets(), number);
    state_.targets = u8(targets_.size());
    room_known_ = port_.start_room(state_.course, room_);
    if (state_.phase == Phase::Ready) {
        shutters_.shut(port_, now.posts);
        if (!COOP_MUT("the_old_time_stands")) port_.forget_last_shot();
    } else {
        shutters_.doubt();
    }
    COOP_INFO("ranges: course %s, attempt %u, %d targets", state_.course.c_str(), number, int(state_.targets));
}

void CourseHost::end(Phase how) {
    state_.phase = how;
    state_.posts = 0;
    ends_at_ = -1;
    if (how == Phase::Completed) {
        state_.elapsed = result_.elapsed;
        state_.points = result_.points;
        state_.medal = u8(result_.medal & 3);
    }
    news_ = true;
    COOP_INFO("ranges: course %s is over: %s", state_.course.c_str(), how == Phase::Dropped ? "called off" : words(state_).c_str());
}

bool CourseHost::look(double host_time, u8 others, u8 heard) {
    now_ = host_time;
    heard_ = heard;
    if (ends_at_ >= 0 && now_ >= ends_at_) end_now();
    const Standing now = port_.standing();
    if (!now.there) {
        if (state_.phase != Phase::None) {
            forget();
            news_ = fresh_ = true;
        }
        return news_;
    }
    // "Retry" sets it up twice in one frame, and what counts is what stands at its end.
    if (now.made != made_ && !(COOP_MUT("nobody_hears_of_another_try") && made_)) {
        begin(now);
    } else if (state_.phase == Phase::Ready && runs(now)) {
        state_.phase = Phase::Running;
        news_ = true;
    } else if (goes_on(state_.phase) && !now.judged) {
        end(!has_result_ ? Phase::Dropped : result_.completed ? Phase::Completed : Phase::Failed);
    }
    has_result_ = false;
    if (goes_on(state_.phase)) watch_the_clock(now);

    // He has gone up again, or was put back to the lobby after a death. His own game leaves everything as it is.
    if (state_.phase == Phase::Ready && room_known_ && distance(port_.feet(), room_.p) > kFar) {
        if (far_since_ < 0) far_since_ = now_;
        if (now_ - far_since_ > kGone && !COOP_MUT("goes_on_without_the_host")) end(Phase::Dropped);
    } else {
        far_since_ = -1;
    }

    // Who has gone has taken his along, or somebody else has it by now. When he is back he needs another one.
    if (!COOP_MUT("who_comes_back_has_none")) laid_out_ &= others;
    const bool on = state_.phase == Phase::Ready || goes_on(state_.phase);
    for (int p = 1; on && p < rep::kMaxPeers && !COOP_MUT("one_gun_for_all"); p++)
        if ((others & bit(p)) && !(laid_out_ & bit(p))) {
            laid_out_ |= bit(p);
            port_.lay_out(std::popcount(laid_out_));
        }

    const int posts = std::min(now.posts, Course::kMostPosts);
    const u8 held = hands_on(port_, posts);
    u8 theirs = 0;
    for (int p = 1; p < rep::kMaxPeers; p++) {
        if (!goes_on(state_.phase) || (!(others & bit(p)) && !COOP_MUT("who_has_gone_holds_on"))) hands_[size_t(p)] = 0;
        // Of who is silent for a while nobody knows it; when he is back he does not say it again.
        if (heard & bit(p)) theirs |= hands_[size_t(p)];
    }
    const u8 open = u8(alive(port_, held) | (theirs & u8((1 << posts) - 1)));
    shutters_.look(port_, posts, held, open);
    if (const u8 told = goes_on(state_.phase) ? open : u8(0); told != state_.posts) {
        state_.posts = told;
        news_ = true;
    }
    return news_;
}

bool CourseHost::act(const Act& a, rep::PeerId from) {
    if (!goes_on(state_.phase) || (a.run != state_.number && !COOP_MUT("an_old_attempt_counts"))) return false;
    switch (a.what) {
        case Act::What::Shots: {
            const Standing now = port_.standing();
            const float last = a.to && !COOP_MUT("the_last_shot_is_the_hosts") ? std::max(now.last_shot, on_the_clock(a.time, now)) : now.last_shot;
            port_.count_shots({a.to, COOP_MUT("outside_is_free_for_friends") ? 0 : a.from, COOP_MUT("steel_that_stands_was_missed") ? 0 : a.struck}, last);
            return true;
        }
        case Act::What::Post:
            if (from >= rep::kMaxPeers) return false;
            hands_[from] = u8(a.to ? hands_[from] | bit(a.target) : hands_[from] & ~bit(a.target));
            return true;
        case Act::What::End:
            if (may_end()) ends_at_ = now_, end_now();
            return true;
        default: return targets_.act(a);
    }
}

// ---- guest

u32 CourseGuest::wanted() const {
    if (now_.number == not_here_ || now_.number == left_) return 0;
    if (now_.phase == Phase::Ready || goes_on(now_.phase)) return now_.number;
    // Who comes when the result is there already waits for the next one.
    return over(now_.phase) && now_.number == stands_ ? stands_ : 0;
}

bool CourseGuest::near() const { return distance(port_.feet(), room_.p) < CourseHost::kFar; }

void CourseGuest::answered(u32 number) {
    targets_.answered(number);
    answered_ = std::max(answered_, number);
}

void CourseGuest::lost() {
    targets_.answered(~0u);
    last_ = 0;
    tell_posts_ = true;
}

void CourseGuest::hear(double now) {
    for (Course& c : std::exchange(told_, {})) {
        // An end must be read even if the next beginning has come with it.
        if (due_ && c.number != now_.number) show_result();
        // The host has gone up before the start, or his side of this is off.
        const bool went_on = attempt() && now_.number == attempt() && (now_.phase == Phase::Ready || goes_on(now_.phase));
        if (went_on && (c.phase == Phase::Dropped || c.phase == Phase::None) && !COOP_MUT("called_off_without_a_word")) port_.say(port_.title(now_.course), "Called off.");
        now_ = std::move(c);
        if (attempt() && now_.number == attempt() && over(now_.phase) && read_ != attempt() && !due_) {
            due_ = true;
            due_since_ = now;
        }
    }
    // What was hit last has to be on its target before the points are worked out.
    if (due_ && (now_.phase == Phase::Failed || last_ <= answered_ || now - due_since_ > kAnswers)) show_result();
}

void CourseGuest::show_result() {
    due_ = false;
    read_ = now_.number;
    if (now_.phase == Phase::Completed && stands_) port_.judge();
    port_.say(port_.title(now_.course), words(now_));
}

void CourseGuest::update(double now, bool guest, bool here) {
    hear(now);
    const bool own = guest && here && !stands_ && port_.standing().there;
    const bool changes = here && (wanted() != stands_ || own);
    if (!stands_ && !changes && step_ == Step::None && !ride_.under_way()) return;

    const Body body = port_.body();
    if (stands_ && body == Body::Dead && !dead_) bring_ = true;
    dead_ = body == Body::Dead;

    if (step_ == Step::None && body == Body::Free) {
        if (changes) {
            step_ = Step::Hands;
            asked_at_ = -1;
            bring_ = false;
            ride_.through([this](double at) { return pass(at); });
        } else if (stands_ && std::exchange(bring_, false)) {
            ride_.to(course_stand_of(self_, room_));
        }
    }
    ride_.update(now);

    if (!stands_) return;
    const bool on = now_.number == stands_ && now_.phase == Phase::Running;
    if (barrier_ && now_.number == stands_ && (goes_on(now_.phase) || over(now_.phase)) && !COOP_MUT("the_barrier_stays")) {
        barrier_ = false;
        port_.open_barrier();
    }
    // Only down there: at the range beside the lobby every shot would be one from outside of the marked places. The button at the end
    // takes it away here, and only the host's says that it is over.
    runs_ = on && (near() || COOP_MUT("the_lobby_costs_points"));
    port_.let_run(runs_);
}

void CourseGuest::follow(double now, bool silent, Outbox& out) {
    look(now, out);
    targets_.follow(now, silent);
}

void CourseGuest::look(double now, Outbox& out) {
    targets_.look(now, &out);
    if (!out.empty()) last_ = out.last();
}

void CourseGuest::late(double now, double host_time, Outbox& out) {
    const bool pressed = std::exchange(pressed_, false);
    const bool on = attempt() && now_.number == attempt() && now_.phase == Phase::Running;
    const auto say = [&](Act a) {
        a.course = true;
        a.run = attempt();
        out.add(a);
    };
    if (!stands_) {
        // He has gone up with a hand on a post.
        for (int i = 0; on && i < Course::kMostPosts; i++)
            if (posted_ & bit(i)) say({.what = Act::What::Post, .target = u8(i), .to = 0});
        posted_ = 0;
        return;
    }

    look(now, out);
    const ShotCount shots = port_.shots();
    int fired = shots.fired - counted_.fired, outside = shots.outside - counted_.outside, struck = shots.struck - counted_.struck;
    counted_ = shots;
    const auto most = [](int n, int at_most = 255) { return u8(std::clamp(n, 0, at_most)); };
    for (; on && (fired > 0 || struck > 0) && !COOP_MUT("friends_shots_do_not_count"); fired -= 255, outside -= 255, struck -= 255)
        say({.what = Act::What::Shots, .from = most(outside, most(fired)), .to = most(fired), .time = host_time, .struck = most(struck)});

    const u8 held = hands_on(port_, posts_), mine = alive(port_, held);
    shutters_.look(port_, posts_, held, u8(mine | (now_.number == stands_ ? now_.posts : 0)));
    if (!on) posted_ = 0;
    for (int i = 0; on && i < posts_; i++)
        if (((mine ^ posted_) & bit(i)) || tell_posts_) say({.what = Act::What::Post, .target = u8(i), .to = u8((mine & bit(i)) != 0)});
    if (on) posted_ = mine, tell_posts_ = false;

    // Behind everything that he has done before.
    if (pressed && on) say({.what = Act::What::End});
    if (!out.empty()) last_ = out.last();
}

/// In the dark, once per frame until it is true.
bool CourseGuest::pass(double now) {
    const auto done = [&] {
        step_ = Step::None;
        return true;
    };
    if (step_ == Step::Kit) {
        if (!kit_there_ && now < kit_until_) return false;
        if (wanted() == stands_) return done();
        step_ = Step::Hands;  // something else is wanted by now
        asked_at_ = -1;
    }
    if (port_.body() == Body::Dead) return done();  // he comes when he is back
    if (asked_at_ < 0) asked_at_ = now;
    if (!port_.hands_are_mine() && now - asked_at_ < kAsks) return false;
    port_.open_hands_of_others();
    if (!change()) return done();
    step_ = Step::Kit;
    kit_until_ = now + kKit;
    return false;
}

/// The smallest step from what stands here to what is wanted. True: his kit is on its way.
bool CourseGuest::change() {
    const u32 next = wanted();
    if (stands_) {
        if (next == stands_) return false;
        take_away();
    } else if (port_.standing().there) {
        // His own: he could begin it because this feature was switched off. The host's begins when he is back in the lobby.
        port_.call_off_own_course();
        port_.move_to(port_.way_back());
        return false;
    }
    if (next) {
        if (!saved_ || COOP_MUT("own_things_twice")) {
            armed_ = port_.save_me();
            saved_ = true;
        }
        const bool with_his_own = now_.mode == 0 && (armed_ || COOP_MUT("without_a_gun_he_has_none"));
        kit_there_ = false;
        const int count = port_.set_up_course(now_.course, with_his_own ? u8(0) : u8(1));
        if (count == int(now_.targets) && port_.start_room(now_.course, room_)) {
            stands_ = next;
            targets_.set_course(port_.course_targets(), next);
            const Standing here = port_.standing();
            posts_ = std::min(here.posts, Course::kMostPosts);
            shutters_.shut(port_, posts_);
            barrier_ = true;
            counted_ = {};
            posted_ = 0;
            tell_posts_ = false;
            port_.move_to(course_stand_of(self_, room_));
            port_.pause_menu(true);
            port_.say(port_.title(now_.course), "Shoot along, every hit counts.");
            return true;
        }
        COOP_WARN("ranges: course %s has %d targets here and %d at the host", now_.course.c_str(), count, int(now_.targets));
        not_here_ = next;
        if (count >= 0) port_.put_down_course();
    }
    go_home();
    return false;
}

void CourseGuest::take_away() {
    port_.put_down_course();
    port_.pause_menu(false);
    stands_ = 0;
    targets_.clear();
    posts_ = 0;
    runs_ = barrier_ = false;
}

void CourseGuest::give_back() {
    if (std::exchange(saved_, false) && !COOP_MUT("own_things_lost")) port_.give_me_back();
}

void CourseGuest::go_home() {
    give_back();
    port_.move_to(port_.way_back());
}

/// Out of it in one go. The game has made it dark itself, or there is no time for it.
void CourseGuest::clear() {
    if (!borrowed() && !ride_.under_way()) return;
    ride_.cancel();
    step_ = Step::None;
    bring_ = false;
    if (stands_) take_away();
    give_back();
}

void CourseGuest::gone_up() {
    if (!stands_ || COOP_MUT("up_there_with_the_kit")) return;
    left_ = stands_;
    clear();
}

void CourseGuest::leave_world() {
    told_.clear();
    now_ = {};
    due_ = false;
    if (stands_ && !COOP_MUT("takes_it_for_the_next_hosts")) stands_ = kLeftOver;
    not_here_ = left_ = read_ = 0;  // the next host counts from the beginning
    last_ = answered_ = 0;
    tell_posts_ = true;
    targets_.forget();
}

void CourseGuest::stop() {
    leave_world();
    const bool home = saved_ && port_.body() != Body::Dead;
    if (saved_ && !home) {
        // Whatever is put on a dead one now would be lost when he comes back. On a range it is lent all the same.
        saved_ = false;
        port_.forget_me();
    }
    clear();
    if (home) port_.move_to(port_.way_back());
}

void CourseGuest::scene_gone() {
    ride_.forget();
    step_ = Step::None;
    stands_ = 0;
    targets_.clear();
    posts_ = 0;
    saved_ = runs_ = barrier_ = bring_ = dead_ = due_ = pressed_ = false;
    port_.forget_me();
}

bool CourseGuest::at_rest() const {
    return told_.empty() && step_ == Step::None && !ride_.under_way() && wanted() == stands_ && !due_ && (!stands_ || targets_.at_rest());
}

}  // namespace coop::ranges
