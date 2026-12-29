#include "game/sound/core.hpp"

#include <cstdio>

#include "base/mutation.hpp"
#include "game/schema.hpp"

namespace coop::sound {

Core::Core(const Table& table, Port& port)
    : port_(port), diary_(table), memory_(table), mouth_(table, port, memory_, counts_, diary_), ears_(table, port, memory_, counts_, diary_) {}

// ---- life

void Core::forget_everything() {
    memory_.clear();
    mouth_.clear();
    ears_.clear();  // last: the game can throw
}

void Core::session_started() {
    counts_ = {};
    diary_.clear();
    forget_everything();
}

void Core::session_ended(bool goes_on) {
    if (goes_on && !COOP_MUT("falls_silent_without_a_word")) mouth_.take_leave();
    forget_everything();
}
void Core::world_opened() { forget_everything(); }
void Core::scene_leaving() { forget_everything(); }

void Core::peer_left(rep::PeerId p) {
    mouth_.left(p);
    ears_.left(p);
}

void Core::peer_silent(rep::PeerId p, bool silent) { ears_.silent(p, silent); }

// ---- questions of the game

bool Core::in_earshot(Vec3 at) {
    for (rep::PeerId p = 0; p < rep::kMaxPeers; p++)
        if (Vec3 ears; port_.ears(p, ears) && distance(ears, at) <= kEarshot) return true;
    return false;
}

void Core::goes_for(rep::PeerId p) {
    if (port_.self() == rep::kHost && p != rep::kHost && port_.in_world(p)) port_.send(game::kTension, {}, rep::Audience::one(p), rep::Delivery::Loose);
}

// ---- sounds of the mod's own

void Core::play(const Event& event, Vec3 where) {
    Sound s;
    s.event = event;
    s.at = where;
    mouth_.tell(s);
    ears_.play(s);
}

void Core::play(const Event& event, rep::EntityId from, int part) {
    Sound s;
    s.event = event;
    s.from = from;
    s.part = part;
    Pose here;
    if (!port_.where(from, part, here)) return;  // nobody would know where it comes from
    s.at = here.p;
    mouth_.tell(s);
    ears_.play(s);
}

void Core::cry(rep::EntityId from, int part, Vec3 where, bool dying) {
    Sound s;
    if (!port_.in_world(port_.self()) || !port_.cry(dying, s)) return;
    s.from = from;
    s.part = part;
    s.at = where;
    s.muffled = true;
    counts_.cried++;
    mouth_.tell(s);
    if (COOP_MUT("cries_to_himself")) ears_.play(s);
}

// ---- frame

void Core::update(double now) { ears_.update(now); }
void Core::late(double now, bool network_tick) { mouth_.late(now, network_tick); }

void Core::numbers(std::string& line) const {
    const Counts& c = counts_;
    char text[360];
    std::snprintf(text, sizeof text,
                  "told %u + %u long, not told %u, swallowed %u; heard %u + %u long, for others %u, his own %u, late %u, far %u, twice %u, unknown %u, bad %u, given up %u, cried %u",
                  c.told, c.begun, c.too_many, c.swallowed, c.heard, c.followed, c.for_others, c.his_own, c.late, c.far, c.twice, c.unknown, c.unreadable, c.given_up, c.cried);
    line += text;
}

}  // namespace coop::sound
