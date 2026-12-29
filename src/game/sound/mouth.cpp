#include "game/sound/mouth.hpp"

#include <algorithm>
#include <cstring>

#include "base/mutation.hpp"
#include "game/applying.hpp"
#include "game/schema.hpp"

namespace coop::sound {

namespace {

constexpr size_t kMostOwn = 60;  // long sounds of one machine; they fit into one event

/// Only these can be told or swallowed. For all others nobody has to look where they come from.
constexpr u16 kSomebodys = kHandling | kBlow | kMind | kWorked;

Because because() {
    if (Quiet::active()) return Because::OfUs;
    return game::Applying::foreign() ? Because::OfRegistry : Because::OfPlay;
}

bool same_bits(Vec3 a, Vec3 b) { return std::memcmp(&a, &b, sizeof a) == 0; }

bool has_place_of_its_own(Source::Is is) {
    return is == Source::Is::Me || is == Source::Is::Item || is == Source::Is::Enemy || is == Source::Is::Player;
}

}  // namespace

void Mouth::clear() {
    for (const Own& o : own_)
        if (o.voice != 0) port_.forget(o.voice);
    own_.clear();
    listening_ = false;
    marks_.clear();
    sounds_.clear();
    here_ = {};
    limits_.clear();
}

void Mouth::take_leave() {
    news_.clear();
    for (const Own& o : own_)
        if (o.told) news_.push_back({o.number, News::What::Cut, {}});
    send(news_, rep::Audience::others());
}

void Mouth::left(rep::PeerId p) {
    if (p < here_.size()) here_[p] = false;
}

// ---- from the hooks

bool Mouth::clashes(Object thing, Object other, Vec3 at) {
    if (!port_.in_world(port_.self()) || because() != Because::OfPlay) return true;
    const Source s = port_.what_is(thing);
    const Verdict verdict = decide_clash(s);
    if (verdict == Verdict::Swallow) {
        counts_.swallowed++;
        return false;
    }
    if (verdict != Verdict::Tell) return true;
    const Source o = other != 0 ? port_.what_is(other) : Source{};
    if (o.is == Source::Is::Own && !COOP_MUT("everybody_hears_his_own_people")) return true;  // the others do not see what it knocks against
    const Mark mark{at, s.entity, has_place_of_its_own(o.is) ? o.entity : rep::kNoEntity};
    if (mark.thing != rep::kNoEntity && mark.other != rep::kNoEntity) {
        // His owner's machine has seen the two meet a moment earlier, and it was heard here.
        Sound pair;
        pair.at = at;
        pair.clash = true;
        pair.from = mark.thing;
        pair.impact.with = mark.other;
        if (memory_.knows(pair, port_.host_time(), port_.self())) {
            counts_.twice++;
            return false;
        }
    }
    marks_.push_back(mark);
    return true;
}

Verdict Mouth::find_out(const Made& made, Sound& s, u16 roles, bool& stranger) {
    stranger = false;
    if (s.clash) {
        const auto mark = std::find_if(marks_.begin(), marks_.end(), [&](const Mark& m) { return same_bits(m.at, s.at); });
        if (mark == marks_.end() || because() != Because::OfPlay) return Verdict::Play;
        s.from = mark->thing;
        s.impact.with = mark->other;
        from_ = Source::Is::Item;
        return Verdict::Tell;
    }
    Source source;
    source.is = Source::Is::Nowhere;
    if (made.object != 0) source = port_.what_is(made.object);
    from_ = source.is;
    const Verdict verdict = decide(roles, source, because());
    // The engine of a drone starts in its first frame, before anybody has written it down.
    stranger = verdict == Verdict::Play && (source.is == Source::Is::Unknown || source.is == Source::Is::Own) && (roles & kMind) && because() == Because::OfPlay && port_.self() == rep::kHost &&
               !COOP_MUT("strangers_stay_strangers");
    const bool known = source.entity != rep::kNoEntity || source.store != 0;
    if (verdict == Verdict::Ask && !known) {
        const Nearby near = port_.around(s.at, kNearItem);
        // Mine first: nobody may lose the sound of what he does because a friend's thing lies beside it.
        if (COOP_MUT("a_friends_thing_silences_me") && near.others) return Verdict::Swallow;
        if (near.mine || near.to_hand <= kNearHand) return Verdict::Tell;
        return near.others ? Verdict::Swallow : Verdict::Play;
    }
    s.store = source.store;
    if (has_place_of_its_own(source.is) || known) {
        s.from = source.entity;
        s.part = source.part;
    }
    return verdict == Verdict::Ask ? Verdict::Tell : verdict;
}

Answer Mouth::asks(const Made& made) {
    if (!made.sound.event || !finite(made.sound.at) || !port_.in_world(port_.self())) return {};
    const int row = table_.find(made.sound.event);
    const u16 roles = row >= 0 ? table_[row].roles : u16(0);

    Sound s = made.sound;
    Verdict verdict = Verdict::Play;
    bool stranger = false;
    if (row < 0 || s.clash || (roles & kSomebodys)) verdict = find_out(made, s, roles, stranger);
    if (verdict == Verdict::Swallow) {
        counts_.swallowed++;
        diary_.note(s.event, Diary::What::NotHere, from_);
        return {.play = false};
    }
    if (verdict == Verdict::Tell) diary_.note(s.event, Diary::What::Told, from_);
    memory_.note(s, port_.host_time(), port_.self());
    if (row >= 0 && table_[row].held && !s.clash) {
        const Own* o = verdict == Verdict::Tell || stranger ? follow(std::move(s), stranger ? made.object : 0) : nullptr;
        return {.follow = o ? o->number : 0};
    }
    if (verdict == Verdict::Tell) sounds_.push_back(std::move(s));
    return {};
}

Mouth::Own* Mouth::follow(Sound&& s, Object stranger) {
    if (own_.size() >= kMostOwn) {
        counts_.too_many++;
        return nullptr;
    }
    Own& o = own_.emplace_back();
    o.number = ++number_;
    o.sound = std::move(s);
    o.stranger = stranger;
    return &o;
}

/// The host opens his game to others while drones are flying. Or this feature was off for a while: then the things of the
/// others have made their noise here by themselves, and from now on their owners tell it.
void Mouth::listen_in() {
    running_.clear();
    port_.running(table_, running_);
    for (auto& [made, voice] : running_) {
        Sound s = made.sound;
        const int row = table_.find(s.event);
        bool stranger = false;
        const Verdict verdict = row >= 0 ? find_out(made, s, table_[row].roles, stranger) : Verdict::Play;
        Own* o = verdict == Verdict::Tell || stranger ? follow(std::move(s), stranger ? made.object : 0) : nullptr;
        if (o) o->voice = voice;
        else if (verdict == Verdict::Swallow && !COOP_MUT("what_runs_is_heard_twice")) to_end_.push_back(voice);
        else port_.forget(voice);
    }
}

void Mouth::follows(u32 follow, Voice voice) {
    const auto o = std::find_if(own_.begin(), own_.end(), [&](const Own& x) { return x.number == follow; });
    if (o == own_.end()) {
        if (voice != 0) port_.forget(voice);
        return;
    }
    if (voice == 0) own_.erase(o);
    else o->voice = voice;
}

void Mouth::stopped(Voice voice) {
    for (Own& o : own_)
        if (o.voice == voice && voice != 0) o.cut = true;
}

void Mouth::turned(Voice voice, Dial d, float value) {
    for (Own& o : own_)
        if (o.voice == voice && voice != 0) o.sound.dials.set(d, value);
}

void Mouth::tell(const Sound& s) {
    if (because() == Because::OfPlay && port_.in_world(port_.self())) sounds_.push_back(s);
}

void Mouth::for_others(const Made& made) {
    const int row = table_.find(made.sound.event);
    if (row < 0 || !finite(made.sound.at) || !port_.in_world(port_.self())) return;
    Sound s = made.sound;
    bool stranger = false;
    if (find_out(made, s, table_[row].roles, stranger) == Verdict::Tell) sounds_.push_back(std::move(s));
}

// ---- the end of the frame

void Mouth::late(double now, bool network_tick) {
    marks_.clear();
    if (!port_.in_world(port_.self())) {
        sounds_.clear();
        listening_ = false;
        return;
    }
    if (!listening_ && !COOP_MUT("what_runs_is_not_told")) listen_in();
    listening_ = true;
    look_at_own(now, network_tick);
    greet_newcomers();

    counts_.too_many += u32(limits_.thin_out(sounds_, now));
    if (!sounds_.empty()) {
        bytes_.clear();
        encode(table_, sounds_, bytes_);
        if (port_.send(game::kSound, bytes_, rep::Audience::others(), rep::Delivery::Loose)) counts_.told += u32(sounds_.size());
        sounds_.clear();
    }

    end_all(port_, to_end_);  // last, because the game can throw
}

void Mouth::look_at_own(double now, bool network_tick) {
    news_.clear();
    std::erase_if(own_, [&](Own& o) {
        if (look_at(o, now, network_tick)) return false;
        if (o.voice != 0 && std::find(to_end_.begin(), to_end_.end(), o.voice) == to_end_.end()) port_.forget(o.voice);
        return true;
    });
    send(news_, rep::Audience::others());
}

/// False: it has ended, and there is nothing more to say about it.
bool Mouth::look_at(Own& o, double now, bool network_tick) {
    const Life life = o.voice != 0 ? port_.life(o.voice) : Life::Over;
    if (o.stranger != 0) {
        if (o.since == 0) o.since = now;
        if (o.cut || life == Life::Over || now - o.since > kStranger) return false;
        if (!network_tick) return true;
        bool still = false;
        if (find_out({o.stranger, o.sound}, o.sound, table_[table_.find(o.sound.event)].roles, still) != Verdict::Tell) return still;
        o.stranger = 0;
        diary_.note(o.sound.event, Diary::What::Told, from_);
    }
    if (life != Life::Stranded) o.stranded = 0;
    else if (o.stranded == 0) o.stranded = now;
    if (!o.cut && life != Life::Over) {
        // The one who has the thing now decides about it, and my game will never end what it has begun.
        const bool lost = o.sound.from != rep::kNoEntity && port_.owner(o.sound.from) != port_.self() && !COOP_MUT("lost_things_go_on_here");
        const bool abandoned = o.stranded != 0 && now - o.stranded > kRingsOut && !COOP_MUT("nobody_ends_what_is_put_away");
        if (lost || abandoned) {
            o.cut = true;
            to_end_.push_back(o.voice);
        }
    }
    const bool ended = o.cut || life == Life::Over;

    if (!o.told) {
        if (ended) return false;  // begun and ended in one frame: nobody has heard it here either
        o.told = true;
        o.word = now;
        o.dials_told = o.sound.dials;
        news_.push_back({o.number, News::What::Goes, o.sound});
        counts_.begun++;
        return true;
    }
    if (o.sound.dials != o.dials_told && (network_tick || (ended && !COOP_MUT("the_last_turn_is_lost")))) {
        News turned{o.number, News::What::Turned, {}};
        turned.sound.dials = o.sound.dials;
        o.dials_told = o.sound.dials;
        news_.push_back(std::move(turned));
    }
    if (ended) {
        news_.push_back({o.number, o.cut ? News::What::Cut : News::What::Over, {}});
        return false;
    }
    if (now - o.word >= kWord && !COOP_MUT("long_ones_are_said_once")) {
        o.word = now;
        news_.push_back({o.number, News::What::Goes, o.sound});
    }
    return true;
}

void Mouth::greet_newcomers() {
    for (rep::PeerId p = 0; p < rep::kMaxPeers; p++) {
        const bool here = p != port_.self() && port_.in_world(p);
        if (here && !here_[p] && !COOP_MUT("newcomers_hear_nothing")) {
            news_.clear();
            for (const Own& o : own_)
                if (o.told) news_.push_back({o.number, News::What::Goes, o.sound});
            send(news_, rep::Audience::one(p));
        }
        here_[p] = here;
    }
}

void Mouth::send(std::span<const News> news, rep::Audience to) {
    while (!news.empty()) {
        const auto some = news.first(std::min(news.size(), kMostSounds));
        bytes_.clear();
        encode(table_, some, bytes_);
        port_.send(game::kLongSound, bytes_, to, rep::Delivery::Ordered);
        news = news.subspan(some.size());
    }
}

}  // namespace coop::sound
