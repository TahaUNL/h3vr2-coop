#include "game/map/explored.hpp"

#include <utility>

#include "base/bytes.hpp"
#include "base/log.hpp"
#include "base/mutation.hpp"
#include "game/schema.hpp"
#include "rep/replicator.hpp"

namespace coop::map {

namespace {

constexpr double kPatience = 3;  // seconds; a host who is there answers within a round trip

int bytes_for(int places) { return (places + 7) / 8; }

}  // namespace

// ---- on the wire

Message::Message(const Level& level, const Bits& these) {
    Writer w(bytes_);
    w.u32(level.plan);
    for (int i = 0; i < bytes_for(level.size); i++) w.u8(these.byte(i));
    size_ = w.size();
}

Heard read(Bytes bytes, const Level& level, Bits& out) {
    out = {};
    if (bytes.empty()) return Heard::Nothing;
    Reader r(bytes);
    const bool same = r.u32() == level.plan || COOP_MUT("another_plan_is_opened");
    if (!same || int(r.remaining()) != bytes_for(level.size)) return Heard::Wrong;
    Bits these;
    for (int i = 0; i < bytes_for(level.size); i++) these.add_byte(i, r.u8());
    for (int i = level.size; i < bytes_for(level.size) * 8; i++)
        if (these.has(i)) return Heard::Wrong;
    out = these;
    return Heard::Good;
}

// ---- the session

void Explored::begin(rep::Replicator& registry, bool host) {
    registry_ = &registry;
    host_ = host;
    begun_ = false;
}

void Explored::stop(bool alone) {
    if (alone) withdraw(), reads_ = false;
    begun_ = false;
    registry_ = nullptr;
}

void Explored::heard(Bytes bytes, rep::PeerId who) {
    if (!host_ || !begun_) return;
    if (!port_.has_record() && COOP_MUT("deaf_in_the_tube")) return;
    Bits these;
    if (read(bytes, level_, these) != Heard::Good) {
        if (!std::exchange(complained_, true)) COOP_WARN("map: what player %d has explored does not fit this level", int(who));
        return;
    }
    common_ |= these;
}

/// Host: he does not listen here any more. Else they would say what they find again and again, and wait for an answer. What is open stays open for everybody.
void Explored::withdraw() {
    if (host_ && begun_ && registry_ && !COOP_MUT("goes_without_a_word")) registry_->set_state(says_, game::run_state::kOpen, {});
}

std::vector<u8> Explored::at_the_end() {
    if (!host_ || !begun_) return {};
    // The game's scripts are in the middle of a frame: his last step counts as well.
    if (port_.has_record()) port_.read(mine_);
    common_ |= kept_ |= mine_;
    const Message message(level_, common_);
    const Bytes bytes = message;
    return std::vector<u8>(bytes.begin(), bytes.end());
}

void Explored::ended(const run::LevelId& level, Bytes at_the_end) {
    if (host_ || at_the_end.empty() || COOP_MUT("the_last_word_is_not_heard")) return;
    ended_level_ = level;
    ended_.assign(at_the_end.begin(), at_the_end.end());
    if (!reads_ || COOP_MUT("the_last_word_waits_for_a_frame")) return;  // his level is not finished yet
    hear_the_end();
    open_what_is_shut();
}

/// Kept until the level is there that it speaks of.
void Explored::hear_the_end() {
    if (ended_.empty() || ended_level_ != run::LevelId{level_.run, level_.stage}) return;
    Bits all;
    if (read(ended_, level_, all) == Heard::Good) kept_ |= all;
    ended_.clear();
}

// ---- frame

void Explored::update(double now, u32 visit, const Level* here, rep::EntityId says) {
    now_ = now;
    const bool shared = here && registry_ && says != rep::kNoEntity;
    // Who tries to get back to a lost host goes on exploring, also when the connection was gone again before the level was open for him.
    const bool counts = shared || (!COOP_MUT("forgets_what_he_found_alone") && ((reads_ && visit == visit_) || !COOP_MUT("counts_only_where_it_was_shared")));
    if (!std::exchange(reads_, here && counts)) look_ = true;  // nobody has looked for a while: he may have opened something meanwhile
    if (!shared) {
        withdraw();
        begun_ = false;
    }
    if (!reads_) return;
    if (*here != level_) {
        if (!COOP_MUT("the_next_level_is_open")) kept_ = common_ = {};
        level_ = *here;
        begun_ = false;
    }
    if (visit != visit_) {
        // Another scene, also when it is the same level once more: his game has a new book for it, and everything is shut there.
        visit_ = visit;
        look_ = true;
        mine_ = {};
    }
    if (shared) says_ = says;
    if (shared && !begun_) {
        begun_ = look_ = news_ = true;
        led_ = complained_ = false;
        common_ = asked_ = said_ = {};
        said_at_ = rep::kNoEntity;
    }
    if (begun_ && std::exchange(news_, false)) hear();
    hear_the_end();
    open_what_is_shut();
}

/// Whatever is known to be open, and is not in my game.
void Explored::open_what_is_shut() {
    if (!port_.has_record() && !COOP_MUT("opens_before_he_is_out")) return;
    if (look_) port_.read(mine_), look_ = false;
    const Bits fresh = (common_ | kept_) - mine_;
    if (!fresh.any() || COOP_MUT("only_my_own_places")) return;
    if (COOP_MUT("tries_only_once")) mine_ |= fresh;
    if (COOP_MUT("one_sum_for_each_place")) {
        for (int i = 0; i < level_.size; i++)
            if (Bits one; fresh.has(i)) one.add(i), port_.open(one);
    } else {
        port_.open(fresh);
    }
    mine_ |= fresh;  // now it has done it. If it throws, the next frame tries once more
}

void Explored::late() {
    if (!reads_) return;
    if (port_.has_record()) {
        look_ |= port_.moved();
        if (look_) port_.read(mine_), look_ = false;
    }
    kept_ |= mine_;
    if (!begun_) return;
    if (host_) publish();
    else tell();
}

void Explored::hear() {
    const rep::Entity* e = registry_->find(says_);
    Bits all;
    const Heard heard = read(e ? e->state(game::run_state::kOpen) : Bytes{}, level_, all);
    if (heard == Heard::Wrong && !std::exchange(complained_, true)) COOP_WARN("map: what the host says about what is open does not fit this level: everybody has his own");
    if (host_) {
        // My own words, from before this part of me began anew.
        led_ = true;
        if (heard == Heard::Good) common_ |= all, said_ = all, said_at_ = says_;
        return;
    }
    led_ = heard == Heard::Good;
    common_ = all;
    if (!led_) asked_ = {};
}

/// Never empty, also when nothing is open yet: by the field the others know that I am there.
void Explored::publish() {
    common_ |= kept_;
    if (said_at_ == says_ && said_ == common_) return;
    if (!registry_->set_state(says_, game::run_state::kOpen, Message(level_, common_))) return;
    said_ = common_;
    said_at_ = says_;
}

void Explored::tell() {
    if (!led_) return;
    // Nobody hears it while he is silent. It is still on its way.
    if (registry_->silent(rep::kHost)) asked_at_ = now_;
    asked_ = COOP_MUT("told_in_every_frame") ? Bits{} : asked_ - common_;
    if (asked_.any() && now_ - asked_at_ > kPatience && !COOP_MUT("never_asks_again")) asked_ = {};
    const Bits fresh = kept_ - common_ - asked_;
    if (!fresh.any()) return;
    if (!registry_->send_event(rep::kNoEntity, game::kOpened, Message(level_, fresh), rep::Audience::host(), rep::Delivery::Ordered)) return;
    if (!asked_.any()) asked_at_ = now_;
    asked_ |= fresh;
}

}  // namespace coop::map
