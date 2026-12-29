#include "game/sound/ears.hpp"

#include <algorithm>
#include <bit>
#include <utility>

#include "base/mutation.hpp"
#include "game/schema.hpp"

namespace coop::sound {

namespace {

/// It comes from a mouth. The game keeps hold of all speech, to be able to end it; a toy that says something has no mouth, and nobody holds it.
bool speaks(const Table& table, const Sound& s) {
    const int row = s.line.empty() ? -1 : table.find(s.event);
    return row >= 0 && table[row].held;
}

}  // namespace

Ears::Ears(const Table& table, Port& port, Memory& memory, Counts& counts, Diary& diary)
    : table_(table), port_(port), memory_(memory), counts_(counts), diary_(diary), standing_(size_t(table.size()), kNotAsked) {
    static_assert(kSpeakers == 64, "one bit for each");
}

void Ears::clear() {
    waiting_.clear();
    news_.clear();
    for (Held& h : held_) silence(h);
    held_.clear();
    // What is short rings out by itself.
    for (const Playing& p : playing_) port_.forget(p.voice);
    playing_.clear();
    speakers_ = 0;
    tensions_ = 0;
    // The game loads its sounds when it starts, and again for another language: whoever asked too early asks once more.
    if (!COOP_MUT("unknown_for_ever"))
        for (signed char& is : standing_)
            if (is == kUnknown) is = kNotAsked;
    others_.clear();
    end_all(port_, to_end_);
}

void Ears::left(rep::PeerId who) {
    std::erase_if(waiting_, [&](const Waiting& w) { return w.by == who; });
    std::erase_if(news_, [&](const Due& d) { return d.by == who; });
    std::erase_if(held_, [&](Held& h) {
        if (h.by != who || COOP_MUT("leavers_go_on_honking")) return false;
        silence(h);
        return true;
    });
}

void Ears::silent(rep::PeerId who, bool is) {
    if (!is || COOP_MUT("silent_ones_go_on")) return;  // when he is back he will speak of what still goes on
    // What the others say comes through the host too.
    for (Held& h : held_)
        if ((h.by == who || who == rep::kHost) && h.state != Held::State::Rests) {
            silence(h);
            h.state = Held::State::Muted;
        }
}

// ---- what they send

void Ears::event(rep::EventKind kind, Bytes bytes, rep::PeerId from, double time) {
    if (from >= rep::kMaxPeers) return;
    switch (kind) {
        case game::kSound: {
            if (!decode(table_, bytes, sounds_in_)) {
                counts_.unreadable++;
                return;
            }
            auto at = std::upper_bound(waiting_.begin(), waiting_.end(), time, [](double t, const Waiting& w) { return t < w.time; });
            for (Sound& s : sounds_in_) {
                const StandIn here = for_others(table_, s.event);
                const bool as_it_is = here.event == s.event || COOP_MUT("his_pain_is_mine");
                if (!as_it_is && !here.event) {
                    counts_.his_own++;
                    diary_.heard(s.event, {}, from);
                    continue;
                }
                Waiting w{from, time, std::move(s), {}};
                if (!as_it_is) {
                    w.his = std::exchange(w.sound.event, here.event);
                    if (here.intensity >= 0) w.sound.dials.set(Dial::Intensity, here.intensity);
                }
                at = waiting_.insert(at, std::move(w)) + 1;
            }
            return;
        }
        case game::kLongSound:
            if (!decode(table_, bytes, news_in_)) {
                counts_.unreadable++;
                return;
            }
            for (News& n : news_in_) news_.push_back({from, time, std::move(n)});
            return;
        case game::kTension:
            if (from == rep::kHost) tensions_++;
            return;
        default: return;
    }
}

// ---- the frame

void Ears::update(double now) {
    now_ = now;
    look_at_clocks();
    follow_things();
    hear_news();
    look_at_held();
    end_all(port_, to_end_);
    play_waiting();
    for (; tensions_ > 0; ) {
        tensions_--;
        port_.raise_music();
    }
}

void Ears::look_at_clocks() {
    // Nobody is shown later than this. If he seems to be, his clock hangs, and the one of the session has to do.
    constexpr double kLongest = 0.7;
    const double host_time = port_.host_time();
    for (rep::PeerId p = 0; p < rep::kMaxPeers; p++) {
        const double playback = port_.playback(p);
        shown_[p] = playback > 0 && !COOP_MUT("plays_at_once") ? std::max(playback, host_time - kLongest) : host_time;
    }
}

void Ears::follow_things() {
    for (size_t i = 0; i < playing_.size();) {
        Playing& p = playing_[i];
        const bool over = port_.life(p.voice) == Life::Over, endless = !p.held && now_ - p.since > kLongestShort;
        if (over || endless) {
            const Playing gone = p;
            playing_.erase(playing_.begin() + std::ptrdiff_t(i));
            if (over) port_.forget(gone.voice);
            else to_end_.push_back(gone.voice);
            release(gone);
            continue;
        }
        // When the thing is gone the speaker stays where it was.
        Pose at;
        if (p.speaker >= 0 && port_.where(p.from, p.part, at)) port_.put(p.speaker, at);
        i++;
    }
}

void Ears::release(const Playing& p) {
    if (p.speaker >= 0) speakers_ &= ~(u64(1) << p.speaker);
}

void Ears::hear_news() {
    // In the order in which each has sent it, whatever the times say.
    std::array<bool, rep::kMaxPeers> waits{};
    for (size_t i = 0; i < news_.size();) {
        if ((waits[news_[i].by] && !COOP_MUT("the_end_overtakes")) || news_[i].time > shown_[news_[i].by]) {
            waits[news_[i].by] = true;
            i++;
            continue;
        }
        const Due d = std::move(news_[i]);
        news_.erase(news_.begin() + std::ptrdiff_t(i));
        hear(d);
    }
}

void Ears::hear(const Due& d) {
    const auto h = std::find_if(held_.begin(), held_.end(), [&](const Held& x) { return x.by == d.by && x.number == d.news.number; });
    if (h == held_.end()) {
        if (d.news.what != News::What::Goes) return;
        Held& begun = held_.emplace_back();
        begun.by = d.by;
        begun.number = d.news.number;
        begun.time = d.time;
        begun.sound = d.news.sound;
        begun.word = now_;
        return;
    }
    switch (d.news.what) {
        case News::What::Goes:
            h->word = now_;
            if (h->state == Held::State::Muted) h->state = Held::State::Begins;
            break;
        case News::What::Turned:
            h->sound.dials.add(d.news.sound.dials);
            for (int k = 0; k < kDials; k++)
                if (h->state == Held::State::Sounds && d.news.sound.dials.has(Dial(k))) port_.turn(h->voice, Dial(k), d.news.sound.dials[Dial(k)]);
            break;
        case News::What::Over: h->ends = now_ + kRingsOn; break;
        case News::What::Cut:
            if (COOP_MUT("cut_is_not_heard")) break;
            silence(*h);
            held_.erase(h);
            break;
    }
}

void Ears::look_at_held() {
    // One that throws is not asked again: it rests.
    for (size_t i = 0; i < held_.size();) {
        if (look_at(held_[i])) {
            i++;
            continue;
        }
        silence(held_[i]);
        held_.erase(held_.begin() + std::ptrdiff_t(i));
    }
}

/// False: it is over.
bool Ears::look_at(Held& h) {
    using State = Held::State;
    // The one who has the thing now is somebody else, or nobody: whoever has begun it cannot end it any more.
    if (h.sound.from != rep::kNoEntity && port_.owner(h.sound.from) != h.by && !COOP_MUT("things_sound_after_their_end")) return false;
    if (now_ - h.word > kNoWord && !COOP_MUT("waits_for_ever")) {
        counts_.given_up++;
        diary_.note(h.sound.event, Diary::What::GivenUp, h.by);
        return false;
    }
    if (h.ends != 0 && (now_ > h.ends || (h.state != State::Sounds && !COOP_MUT("begins_what_is_over")))) return false;

    if (h.state == State::Sounds &&
        std::none_of(playing_.begin(), playing_.end(), [&](const Playing& p) { return p.voice == h.voice; })) {
        h.state = State::Rests;
        h.voice = 0;
    }
    // He has begun to speak with my player, and the game would have ended his cry for that.
    if (h.state == State::Sounds && !h.sound.line.empty() && h.sound.from != rep::kNoEntity && port_.person(h.sound.from) == Person::Speaks &&
        !COOP_MUT("he_says_two_things_at_once")) {
        silence(h);
        h.state = State::Rests;
    }
    if (h.state == State::Begins) {
        h.state = State::Rests;
        const Spot here = spot(h.sound, true);
        if (!may_play(h.sound, h.by, h.time, here.at.p, true)) return true;
        h.voice = begin(h.sound, here, true);
        if (h.voice != 0) h.state = State::Sounds;
        counts_.followed++;
    }
    return true;
}

void Ears::silence(Held& h) {
    const auto p = std::find_if(playing_.begin(), playing_.end(), [&](const Playing& x) { return x.voice == h.voice; });
    if (h.voice != 0 && p != playing_.end()) {
        release(*p);
        playing_.erase(p);
        to_end_.push_back(h.voice);
    }
    h.voice = 0;
}

void Ears::play_waiting() {
    int left = kMostInAFrame;
    for (size_t i = 0; i < waiting_.size() && left > 0;) {
        const double late = shown_[waiting_[i].by] - waiting_[i].time;
        if (late < 0) {
            i++;
            continue;
        }
        const Waiting w = std::move(waiting_[i]);
        waiting_.erase(waiting_.begin() + std::ptrdiff_t(i));
        if (late > kTooLate && !COOP_MUT("late_ones_are_played")) {
            counts_.late++;
            continue;
        }
        const Spot here = spot(w.sound, false);
        if (!may_play(w.sound, w.by, w.time, here.at.p, false)) continue;
        if (speaks(table_, w.sound)) {
            if (!may_speak(w.sound)) continue;
            Vec3 ears;
            if (port_.is_player(w.sound.from) || COOP_MUT("every_voice_is_a_player"))
                diary_.cried(w.by, w.sound.urgent, port_.ears(port_.self(), ears) ? distance(here.at.p, ears) : 0);
        }
        left--;
        counts_.heard++;
        if (w.his) {
            counts_.for_others++;
            diary_.heard(w.his, w.sound.event, w.by);
        }
        begin(w.sound, here, false);
    }
}

/// As SosigBrain.Speak decides it for the figures of the game.
bool Ears::may_speak(const Sound& s) {
    if (s.from == rep::kNoEntity || COOP_MUT("cries_twice")) return true;
    const auto he = [&](const Playing& p) { return p.speaks && !p.held && p.from == s.from; };
    const auto before = std::find_if(playing_.begin(), playing_.end(), he);
    if (before == playing_.end()) return true;
    if (!s.urgent) return false;
    release(*before);
    to_end_.push_back(before->voice);
    playing_.erase(before);
    return true;
}

// ---- playing

Ears::Spot Ears::spot(const Sound& s, bool held) {
    Spot here;
    here.with_it = s.from != rep::kNoEntity && port_.where(s.from, s.part, here.at);
    // Just taken, just built: the thing is on its way to where its owner has it. A short sound does not wait for that.
    if (here.with_it && !held && distance(here.at.p, s.at) > kAstray) here.with_it = false;
    // Which way it looked nobody has said: then it looks as the game has it when there is only a place.
    if (!here.with_it) here.at = {COOP_MUT("the_place_is_forgotten") ? Vec3{0, -1000, 0} : s.at, {}};
    here.with_it |= held && s.from != rep::kNoEntity;
    return here;
}

bool Ears::may_play(const Sound& s, rep::PeerId by, double time, Vec3 at, bool held) {
    if (!known(s.event)) {
        counts_.unknown++;
        diary_.note(s.event, Diary::What::Unknown, by);
        return false;
    }
    if (memory_.knows(s, time, by)) {
        counts_.twice++;
        if (!s.clash) diary_.note(s.event, Diary::What::Twice, by);  // two owners of one collision are nothing special
        return false;
    }
    Vec3 ears;
    // What goes on may come nearer, or I to it.
    if (!held && (!port_.ears(port_.self(), ears) || distance(at, ears) > (s.clash ? kFarthestClash : kFarthest))) {
        counts_.far++;
        return false;
    }
    if (port_.of_a_shut_store(s) && !COOP_MUT("boxes_are_heard_and_not_seen")) return false;
    if (s.clash && s.impact.with != rep::kNoEntity && port_.person(s.impact.with) == Person::Absent && !COOP_MUT("strangers_are_heard")) return false;
    if (const Person he = s.from != rep::kNoEntity ? port_.person(s.from) : Person::Nobody; he != Person::Nobody) {
        if (he == Person::Absent && !COOP_MUT("strangers_are_heard")) return false;
        // As SosigBrain.Speak decides it: whoever is speaking bears it in silence, if it is not urgent. Whoever has told it cannot know with whom he speaks here.
        if (he == Person::Speaks && !s.line.empty() && !COOP_MUT("he_says_two_things_at_once")) {
            if (!s.urgent) return false;
            port_.hush(s.from);
        }
    }
    memory_.note(s, time, by);
    return true;
}

Voice Ears::begin(const Sound& s, const Spot& here, bool held) {
    int speaker = -1;
    if (here.with_it && ~speakers_ != 0) speaker = std::countr_one(speakers_);

    signed char& is = standing(s.event);
    is = is < kFine + 2 ? static_cast<signed char>(is + 1) : kUnknown;  // one that throws three times in a row is left alone
    const Voice voice = port_.play(s, speaker, here.at);
    is = kFine;
    if (voice == 0) return 0;
    if (speaker >= 0) speakers_ |= u64(1) << speaker;
    playing_.push_back({voice, speaker, s.from, s.part, now_, held, speaks(table_, s)});
    return voice;
}

void Ears::play(const Sound& s) {
    if (known(s.event)) begin(s, spot(s, false), false);
}

signed char& Ears::standing(const Event& e) {
    if (const int row = table_.find(e); row >= 0) return standing_[size_t(row)];
    for (auto& [event, is] : others_)
        if (event == e) return is;
    return others_.emplace_back(e, kNotAsked).second;
}

bool Ears::known(const Event& e) {
    if (!e) return false;
    signed char& is = standing(e);
    if (is < 0) {
        // If the game throws, it is asked again with the next sound, but not for ever.
        is = is > kNotAsked - 3 ? static_cast<signed char>(is - 1) : kUnknown;
        const bool yes = port_.known(e);
        is = yes ? kFine : kUnknown;
    }
    return is != kUnknown;
}

}  // namespace coop::sound
