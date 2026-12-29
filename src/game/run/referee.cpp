#include "game/run/referee.hpp"

#include "base/mutation.hpp"

namespace coop::run {

Standing standing(const Contender& c) {
    const bool gets_up = c.spared >= 0 && c.spared < kOnTheWay && !COOP_MUT("spared_and_lost");
    if (!c.in_world && c.loading >= kOnTheWay) return Standing::Gone;
    if (c.silent >= 10 && COOP_MUT("a_gap_loses_the_run")) return Standing::Down;
    if (c.out && !COOP_MUT("who_comes_back_to_watch_is_up")) return Standing::Down;
    if (c.in_world && c.dead) return gets_up || c.no_number < kNoNumber ? Standing::Up : Standing::Down;
    return Standing::Up;
}

namespace {

/// He plays right now, so the end of the level concerns him.
bool plays(const Contender& c) { return c.in_world && c.silent <= 0 && !c.dead && !c.out; }

const Contender* find(std::span<const Contender> all, rep::PeerId peer) {
    for (const Contender& c : all)
        if (c.peer == peer) return &c;
    return nullptr;
}

}  // namespace

rep::PeerId Referee::who() const { return waiting_ ? queue_[0].peer : rep::kNoPeer; }

bool Referee::pulled(rep::PeerId peer, const Exit& exit, double now) {
    if (counting_ && !(exit == exit_)) return false;
    if (!counting_) {
        counting_ = true;
        exit_ = exit;
        ends_ = now + kCountdown;
        waiting_ = 0;
    }
    for (size_t i = 0; i < waiting_; i++)
        if (queue_[i].peer == peer) return true;
    if (waiting_ < queue_.size()) queue_[waiting_++] = {peer, 0};
    return true;
}

void Referee::leave_queue(size_t at) {
    for (; at + 1 < waiting_; at++) queue_[at] = queue_[at + 1];
    waiting_--;
}

/// Lost by a death only. A gap in the network, a headset on somebody's forehead or a battery must not cost those who watch the whole run.
bool Referee::nobody_up(std::span<const Contender> all, Verdict& verdict) {
    u8 up = 0, down = 0;
    for (const Contender& c : all) {
        const Standing s = standing(c);
        if (s == Standing::Up) up |= u8(1 << c.peer);
        if (s == Standing::Down) down |= u8(1 << c.peer);
    }
    if (COOP_MUT("one_dead_is_enough") && down) up = 0;
    if (up || !down) {
        up_ = up;
        return false;
    }
    // Of those who were up last nobody has died: they are not here any more.
    const bool all_gone = up_ != 0 && !(up_ & down) && !COOP_MUT("the_last_one_leaves_and_all_is_lost");
    verdict = all_gone ? Verdict::Relief : Verdict::Lost;
    return true;
}

Referee::Verdict Referee::update(std::span<const Contender> all, double now, double dt) {
    if (Verdict verdict{}; nobody_up(all, verdict)) {
        counting_ = false;
        return verdict;
    }
    if (!counting_) return Verdict::GoesOn;

    for (size_t i = waiting_; i-- > 0;) {
        const Contender* c = find(all, queue_[i].peer);
        const bool here = c && plays(*c) && c->at_exit;
        queue_[i].away = here ? 0 : queue_[i].away + dt;
        // Dead or gone is no change of mind that he could take back.
        if (!c || c->dead || queue_[i].away >= kStepAway) leave_queue(i);
    }
    if (waiting_ == 0 && !COOP_MUT("nobody_can_step_back")) {
        counting_ = false;
        return Verdict::GoesOn;
    }

    bool everybody = true;
    for (const Contender& c : all)
        if ((plays(c) || COOP_MUT("waits_for_the_dead")) && !c.at_exit) everybody = false;
    if (everybody || now >= ends_) {
        counting_ = false;
        return Verdict::Ended;
    }
    return Verdict::GoesOn;
}

}  // namespace coop::run
