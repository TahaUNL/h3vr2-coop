#include "game/combat/core.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "base/hash.hpp"
#include "base/log.hpp"
#include "base/mutation.hpp"
#include "game/applying.hpp"
#include "game/schema.hpp"

namespace coop::combat {

using game::Applying;
using rep::Audience;
using rep::Delivery;

namespace {

constexpr double kExplosionWaits = 5;   // seconds for its prefab to be loaded
constexpr double kForever = 1e18;
/// Seconds. Whoever puts his headset on again is told at once of all that has happened meanwhile. Nobody could hit him while he was away, so
/// what is older than this is over for him. A hole in the network that is shorter than a silence is none of that.
constexpr double kWasAway = 5;
constexpr float kSpared = 1;  // seconds: longer than an explosion takes, with all its fragments
constexpr double kLongestLaunch = 15;   // what an enemy has thrown explodes after four
constexpr int kFlightTicks = 5;         // seven times a second
constexpr float kMuzzleOff = 0.3f;      // metres between the muzzle that is shown and the one that has fired
constexpr float kGoneOn = 2;            // metres that somebody can have run since an enemy has aimed at him: further away he was put there
constexpr float kFastestStep = 0.2f;    // metres in one frame, the same
constexpr float kSamePlace = 0.01f;     // metres: where two links meet a bullet touches both
constexpr int kHeard = 3;               // surfaces that a bullet has met before: what it strikes then nobody hears
constexpr float kHandCovers = 0.12f;    // metres: a hand so near takes a blow for the body

/// Turns the way of `a` into that of `b`, by the shortest way.
Quat turn_between(Vec3 a, Vec3 b) {
    const Vec3 axis = cross(a, b);
    const float sine = length(axis);
    return sine > 1e-6f ? axis_angle(axis / sine, std::atan2(sine, dot(a, b))) : Quat{};
}

/// The places of a contact in the world, in the space of what was hit.
Contact seen_from(const Pose& frame, Contact c) {
    const Pose to_local = inverse(frame);
    c.at = to_local.point(c.at);
    c.normal = to_local.q * c.normal;
    return c;
}

/// And back.
void into_world(const Pose& frame, std::vector<Contact>& contacts) {
    for (Contact& c : contacts) {
        c.at = frame.point(c.at);
        c.normal = frame.q * c.normal;
    }
}

}  // namespace

bool counts_for_me(const Deed& d, rep::PeerId self) {
    if (d.what == Deed::What::Shot) return true;
    if (Applying::foreign()) return false;
    if (d.what != Deed::What::Harm || d.to_me) return true;
    return d.culprit == rep::kNoPeer || d.culprit == self;
}

std::string Counts::text() const {
    char line[256];
    std::snprintf(line, sizeof line, "shots %u out %u shown %u missed, claims %u out %u counted, %u applied here %u passed on", shots_sent, shots_shown,
                  shots_missed, claims_sent, answered, claims_applied, claims_passed);
    std::string s = line;
    const auto add = [&](const char* what, u32 n) {
        if (n > 0) s += std::string(", ") + std::to_string(n) + " " + what;
    };
    add("blasts out", blasts_told);
    add("blasts shown", blasts_shown);
    add("BLASTS LOST", blasts_lost);
    add("swings out", swings_told);
    add("swings have hit me", swings_hit);
    add("HITS OF UNKNOWN PROJECTILES", strangers);
    add("repeated", repeated);
    add("unreadable", unreadable);
    for (size_t r = 1; r < refused.size(); r++) {
        add((std::string("refused: ") + name_of(Refusal(r))).c_str(), refused[r]);
        add((std::string("of mine refused: ") + name_of(Refusal(r))).c_str(), rejected[r]);
    }
    return s;
}

Core::Core(Port& port, u32 seed) : port_(port), number_(seed) {}

// ---- life

void Core::session_started() {
    forget_everything();
    counts_ = {};
    self_ = port_.self();
    in_session_ = true;
}

void Core::session_ended() {
    for (const Launch& l : launches_)
        if (!host()) port_.remove_launched(l.object);
    forget_everything();
    in_session_ = false;
}

void Core::world_opened() { forget_everything(); }

void Core::forget_everything() {
    shots_.clear();
    blasts_.clear();
    strikes_out_.clear();
    crushed_.clear();
    for (PlayerHit& h : on_players_) h.clear();
    for (puppet::MarkBatch& m : marks_on_players_) m.clear();
    on_drones_.clear();
    on_enemies_.clear();
    swings_.clear();
    clubs_.clear();
    cuts_.clear();
    credited_.clear();
    for (Seen& s : seen_) s.clear();
    earned_by_others_.clear();
    rates_ = {};
    incoming_.clear();
    later_.clear();
    earned_.clear();
    by_hand_.clear();
    queue_.clear();
    explosions_.clear();
    capsules_.clear();
    strikes_.clear();
    launches_.clear();
    burst_.clear();
    exploded_.clear();
    if (!COOP_MUT("knows_the_time_of_the_last_session")) newest_ = {};
}

void Core::peer_left(rep::PeerId peer) {
    if (peer >= rep::kMaxPeers) return;
    seen_[peer].clear();
    if (!COOP_MUT("knows_the_time_of_the_last_session")) newest_[peer] = 0;
    rates_[peer] = {};
    on_players_[peer].clear();
    marks_on_players_[peer].clear();
    for (Launch& l : launches_)
        if (l.mover == peer) l.mover = rep::kHost, port_.free_launched(l.object);
}

// ---- the game fires on this machine

void Core::enter(Tag tag, rep::PeerId by, rep::PeerId doer) {
    scopes_.push_back({Scope::current_, by, doer});
    Scope::current_ = tag;
}

void Core::strikes(u64 projectile) {
    const Projectile& p = projectiles_.find(projectile);
    acting_ = p.doer != rep::kNoPeer ? p.doer : p.by;
}

rep::PeerId Core::deed() const {
    if (acting_ != rep::kNoPeer || scopes_.empty()) return acting_;
    return scopes_.back().doer != rep::kNoPeer ? scopes_.back().doer : scopes_.back().by;
}

rep::PeerId Core::hand_of_launched(i32 object) const {
    const auto known = std::ranges::find(launches_, object, &Launch::object);
    return known != launches_.end() ? known->hand : rep::kNoPeer;
}

void Core::leave() {
    if (scopes_.empty()) return;
    Scope::current_ = scopes_.back().before;
    scopes_.pop_back();
}

void Core::shot_begins(rep::EntityId gun, const Shot& start) {
    shot_ends();  // the end of the last one is missing if the game threw
    if (!in_session_) return;
    enter(start.enemy != rep::kNoEntity ? Tag::Shared : Tag::Own);
    gun_ = gun;
    launching_ = 0;
    recorder_.begin(start);
}

void Core::shot_ends() {
    if (!recorder_.running()) return;
    leave();
    const Shot* shot = recorder_.end();
    if (!shot) return;
    Shot& s = shots_.emplace_back(gun_, *shot).second;
    s.number = next_number();
    s.seed = u32(mix64(s.number));
    if (s.launched) launches_.push_back({s.number, launching_, now_, 0, s});
}

void Core::launched(i32 object, const Flight& flight) {
    if (!recorder_.running()) return;
    recorder_.launched(flight);
    launching_ = object;
}

void Core::projectile_made(u64 id, Vec3 velocity) {
    Projectile p{Scope::current(), kNoItem, kNoItem, length(velocity)};
    if (!scopes_.empty()) p.by = scopes_.back().by, p.doer = scopes_.back().doer;
    if (recorder_.running()) {
        recorder_.projectile(velocity);
        p.ammo = recorder_.start().ammo;
        p.gun = recorder_.start().gun;
    }
    if (in_session_ || p.tag == Tag::Ghost) projectiles_.add(id, p, now_);
}

// ---- hits of my player

bool Core::spares(rep::PeerId by, rep::PeerId whom) const {
    if ((by == rep::kNoPeer && !COOP_MUT("enemies_are_friends")) || whom == rep::kNoPeer) return false;
    return (by != whom || COOP_MUT("nobody_hurts_himself")) && !port_.friendly_fire();
}

Core::Known& Core::struck(i32 collider) {
    for (Known& k : known_)
        if (k.collider == collider) return k;
    return known_.emplace_back(Known{collider, port_.what_is(collider)});
}

/// One bullet, one hit per person, apart from a hand that it goes through before. It can have two contacts all the same: where two links
/// meet it touches both in the same place, each with a share of its energy, and it can glance off and go in beside that. Both count where
/// it has met him first.
bool Core::goes_in(u64 projectile, Struck& s, Vec3& at) {
    if (is_hand(s.part) || COOP_MUT("a_bullet_counts_for_every_link")) return true;
    for (const Entry& e : entries_) {
        if (e.projectile != projectile || e.player != s.player) continue;
        if (s.part != e.part && distance(e.at, at) > kSamePlace) return false;
        s.part = e.part;
        s.frame = e.frame;
        at = e.at;
        return true;
    }
    entries_.push_back({projectile, s.player, s.part, s.frame, at});
    return true;
}

Core::Verdict Core::judge(u64 projectile, i32 collider, const Contact& contact) {
    if (collider == 0) return {};
    const Projectile p = projectiles_.find(projectile);
    // A picture that is still in the air when the session ends must not begin to hurt.
    if (!in_session_ && p.tag != Tag::Ghost) return {};
    if (!projectiles_.knows(projectile)) counts_.strangers++;
    Known& known = struck(collider);
    Struck s = known.what;
    const rep::PeerId by = p.tag == Tag::Own ? self_ : p.by;
    // Every machine has its own people, and what another player does cannot hurt them.
    const bool spared = s.person && another(by) && !COOP_MUT("grenades_of_others_hurt_my_people");
    const bool harmless = s.thing == Thing::Player && spares(by, s.player) && !COOP_MUT("bullets_know_no_friends");
    const u8 action = decide(harmless ? Thing::Friend : s.thing, s.here && !spared, p.tag);
    const bool hit = contact.type == Contact::Type::Enter || contact.type == Contact::Type::Ricochet;

    if ((action & kTake) && !known.asked) {
        known.asked = true;
        known.what.here = port_.wake(collider);
    }
    Contact met = contact;
    if (s.thing == Thing::Player && !s.boxed && hit && (action & (kKeep | kTell))) {
        if (!goes_in(projectile, s, met.at)) return {false, false, {}};
        if (s.here) return {true, false, told_of(s.part, met.at)};
    }
    if ((action & kTell) && hit) {
        const Contact local = seen_from(s.frame, met);
        if (s.thing == Thing::Drone) {
            auto d = std::find_if(on_drones_.begin(), on_drones_.end(), [&](const OnDrone& x) { return x.drone == s.drone && x.hit.piece == s.piece && !x.hit.contacts.empty(); });
            if (d == on_drones_.end()) {
                d = on_drones_.insert(d, OnDrone{s.drone, {}});
                d->hit.piece = u8(s.piece);
            }
            add_bullet(d->hit, local, p.ammo, p.gun, p.speed);
        } else if (s.player < rep::kMaxPeers && port_.can_be_hit(s.player)) {
            add_bullet(on_players_[s.player], s.part, local, p.ammo, p.gun, p.speed);
        }
    }
    // The picture of his weapon has nothing that would write the hit down, as that of his body has.
    if (s.holder != rep::kNoEntity && p.tag == Tag::Own && hit && !COOP_MUT("weapons_stay_in_their_hands")) batch_on(s.holder).add_on_weapon(s.hand, energy(contact));
    // Neither of the two gives way here, and he does it at the host. A bullet that is inside of him pushes as it moves on.
    if (const rep::EntityId him = s.holder != rep::kNoEntity ? s.holder : s.enemy; him != rep::kNoEntity && p.tag == Tag::Own && contact.type != Contact::Type::Start && !COOP_MUT("bullets_push_nobody"))
        batch_on(him).add_push(s.holder != rep::kNoEntity ? puppet::kLinks + s.hand : s.link, push_given(contact), contact.at - s.frame.p);
    // What a friend's bullet strikes here the game would have made a noise of. Of a drone it does (GamePort::hit_drone), and a player is no wall.
    const bool cows = in_session_ && host() && p.tag == Tag::Ghost && hit && contact.depth < kHeard && !(action & kKeep) &&
                      (s.thing == Thing::Enemy || s.thing == Thing::Level || s.thing == Thing::Loose) && !COOP_MUT("a_guest_scares_nobody");
    return {(action & kKeep) != 0, (action & kShow) != 0 && hit, {}, harmless, cows};
}

// ---- my own body

Pose Core::my_part(Part part) const { return is_hand(part) ? Pose{port_.my_hand(part == Part::RightHand), {}} : port_.my_links()[size_t(part)]; }

/// The game hears of a hit on its box, and his wounds are to be where it really was.
Told Core::told_of(Part part, Vec3 at) {
    const puppet::Links links = port_.my_links();
    const Told told = tell(part, at, links, port_.my_height(), port_.my_box(box_for(part, at, links)));
    port_.really_hit(told.at, part, inverse(my_part(part)).point(at));
    return told;
}

std::optional<Core::Blow> Core::struck_by(const Stick& weapon) {
    // Of all that it touches the part in which it is deepest.
    float deepest = 0;
    const auto deeper = [&](const Stick& mine) {
        const float gap = closest(mine, weapon).distance - mine.radius - weapon.radius;
        if (!(gap <= deepest)) return false;
        deepest = gap;
        return true;
    };
    int part = -1;
    const puppet::Links links = port_.my_links();
    for (int p = 0; p < kParts; p++)
        if (deeper(stick_of(Part(p), is_hand(Part(p)) ? my_part(Part(p)) : links[size_t(p)]))) part = p;
    if (part >= 0) {
        const Told told = told_of(Part(part), nearest_in(stick_of(Part(part), my_part(Part(part))), weapon.middle()));
        return Blow{told.box, told.at};
    }
    int box = -1;
    for (int b = 0; b < kBoxes && !COOP_MUT("clubs_meet_only_the_body"); b++)
        if (deeper(stick_of(Box(b), port_.my_box(Box(b))))) box = b;
    if (box >= 0) return Blow{Box(box), {}};
    return {};
}

namespace {
u64 number_of(::game::Component* weapon) { return u64(reinterpret_cast<uintptr_t>(weapon)); }
// For Swings. The numbers of players are below.
constexpr u64 kEnemies = u64(1) << 40, kDrones = u64(1) << 41;
constexpr bool is_cut(puppet::Blow b) { return b == puppet::Blow::BladeIn || b == puppet::Blow::BladeCuts || b == puppet::Blow::BladeOut; }
}  // namespace

/// A sosig that is struck gives way, and the club goes on with him. A picture stands where it is, the hand pushes the club on, and the
/// same swing meets it again and again, often harder than at first. So with a weapon only the first moment of a swing counts. Not with a
/// fist: it is quicker than that, and the game counts all its blows.
bool Core::strikes_anew(rep::EntityId enemy, const puppet::Hit& blow) {
    if (blow.blow != puppet::Blow::Blunt || blow.strength < kTouch || port_.weapon(blow.weapon).item == kNoItem) return true;
    return swings_.meets(number_of(blow.weapon), kEnemies | enemy, now_);
}

void Core::enemy_struck(rep::EntityId enemy, std::span<const puppet::Hit> hits) {
    if (!in_session_ || host() || hits.empty()) return;
    for (size_t begin = 0, end = 0; begin < hits.size(); begin = end) {
        while (end < hits.size() && hits[end].stroke == hits[begin].stroke) end++;
        const std::span<const puppet::Hit> stroke = hits.subspan(begin, end - begin);
        const rep::EntityId thing = stroke[0].weapon ? port_.item_of(stroke[0].weapon) : rep::kNoEntity;
        struck_.clear();
        if (is_cut(stroke[0].blow)) {
            cuts_.add(enemy, stroke, now_, struck_, thing);
        } else {
            const bool counts = strikes_anew(enemy, stroke[0]);
            // What it has painted here is painted: the others are to see it too.
            for (const puppet::Hit& h : stroke)
                if (counts || h.leaf == puppet::Leaf::Paint) struck_.push_back(h);
        }
        if (!struck_.empty()) batch_on(enemy, thing, stroke[0].weapon ? port_.fist(stroke[0].weapon) : u8(0)).add(struck_);
    }
}

EnemyBatch& Core::batch_on(rep::EntityId enemy, rep::EntityId thing, u8 fist) {
    if (COOP_MUT("strokes_name_no_thing")) thing = rep::kNoEntity, fist = 0;
    auto on = std::find_if(on_enemies_.begin(), on_enemies_.end(), [&](const OnEnemy& o) { return o.enemy == enemy && o.thing == thing && o.fist == fist; });
    if (on == on_enemies_.end()) on = on_enemies_.insert(on, {enemy, thing, fist, {}});
    return on->batch;
}

namespace {

/// For the log: whoever sees a round hole in a friend can read there what has made it. Blunt things never do, so they are in capitals.
void tell_of_hole(rep::PeerId victim, puppet::Blow by, const puppet::Mark& mark) {
    if (puppet::is_hole(mark)) COOP_INFO("combat: my %s makes a hole in player %d: %s", by == puppet::Blow::Blunt ? "BLOW" : "blade", int(victim), puppet::in_words(mark).c_str());
}
/// How large the holes of bullets are his own game works out. In a hand there is none.
void tell_of_bullets(rep::PeerId victim, const PlayerHit& h) {
    char where[96];  // a claim has one group for each part
    int n = 0;
    for (const PlayerHit::Bullets& b : h.bullets)
        if (!is_hand(b.part) && n < int(sizeof where)) n += std::snprintf(where + n, sizeof where - size_t(n), "%s%zu in link %d", n > 0 ? ", " : "", b.contacts.size(), int(b.part));
    if (n > 0) COOP_INFO("combat: my bullets make holes in player %d: %s", int(victim), where);
}

}  // namespace

void Core::player_struck(rep::PeerId victim, std::span<const puppet::Hit> hits) {
    if (!in_session_ || victim >= rep::kMaxPeers || victim == self_) return;
    if (spares(self_, victim) && !COOP_MUT("clubs_know_no_friends")) return;
    if (!port_.can_be_hit(victim)) {
        // He is not hurt. What the game has painted on his picture goes again.
        puppet::MarkBatch marks;
        for (const puppet::Hit& h : hits)
            if (h.leaf == puppet::Leaf::Paint) marks.add(h.mark);
        if (!marks.marks().empty()) port_.painted(victim, marks.marks());
        return;
    }
    PlayerHit& hit = on_players_[victim];
    for (const puppet::Hit& h : hits) {
        if (h.link < 0 || h.link >= puppet::kLinks) continue;
        switch (h.leaf) {
            case puppet::Leaf::Paint:
                marks_on_players_[victim].add(h.mark);
                tell_of_hole(victim, h.blow, h.mark);
                break;
            case puppet::Leaf::DamageIntegrity: hit.strain[size_t(h.link)].integrity += h.amount; break;
            case puppet::Leaf::PartiallySever: hit.strain[size_t(h.link)].severed += h.amount; break;
            case puppet::Leaf::DepleteMustard: break;  // of a figure; a player loses health
            case puppet::Leaf::AddBleeding: {
                // The game pulls a blade out without painting anything: a small hole that bleeds.
                if (h.blow != puppet::Blow::BladeOut) break;
                puppet::Mark hole;
                hole.link = u8(h.link);
                hole.at = h.at;
                hole.radius = 0.04f;
                hole.damage = 0.5f;
                hole.deform = 0.2f;
                hole.bleeding = h.amount;
                marks_on_players_[victim].add(hole);
                tell_of_hole(victim, h.blow, hole);
                break;
            }
            case puppet::Leaf::TookDamage: {
                const bool blade = h.blow == puppet::Blow::BladeIn;
                if (!blade && h.blow != puppet::Blow::Blunt) break;
                if (!blade && h.strength >= kTouch) clubs_.meets(number_of(h.weapon), victim, now_);
                PlayerHit::Blow blow;
                blow.part = Part(h.link);
                blow.at = h.at;
                Pose link, hand;
                if (port_.part_pose(victim, blow.part, link)) {
                    const Vec3 at = link.point(h.at);
                    blow.direction = link.q * h.way;  // not `direction`: in a blunt blow the game's own points out of him
                    // A hand in front of the body takes the blow.
                    for (Part p : {Part::LeftHand, Part::RightHand})
                        if (port_.part_pose(victim, p, hand) && distance(hand.p, at) < kHandCovers) blow.part = p, blow.at = inverse(hand).point(at);
                }
                // It also says how he falls if it is his last.
                if (length_sq(blow.direction) < 1e-4f) blow.direction = link.q * -normalized(h.normal, {0, 0, -1});
                const Weapon weapon = port_.weapon(h.weapon);
                blow.weapon = weapon.item;
                blow.amount = blow_amount(blade, h.strength, weapon.own_damage, blow.part);
                if (blow.amount > 0 && swings_.begins(number_of(h.weapon), victim, now_)) hit.blows.push_back(blow);
                break;
            }
        }
    }
}

bool Core::pushed_on(::game::Component* weapon, rep::PeerId victim) const { return clubs_.goes_on(number_of(weapon), victim, now_) && !COOP_MUT("a_claw_is_pushed_in"); }

void Core::drone_struck(rep::EntityId drone, const Pose& frame, Item weapon, float strength, u8 sound, Vec3 at, Vec3 normal) {
    if (!in_session_ || host()) return;
    // Its picture does not give way either.
    if (weapon != kNoItem && strength >= kTouch && !swings_.meets(weapon, kDrones | drone, now_)) return;
    OnDrone& d = on_drones_.emplace_back(OnDrone{drone, {}});
    d.hit.gun = weapon;
    d.hit.strength = strength;
    d.hit.sound = sound;
    d.hit.at = inverse(frame).point(at);
    d.hit.normal = inverse(frame.q) * normal;
}

// ---- other things that happen here

bool Core::explodes(i32 thing, Blast blast) {
    if (!in_session_) return true;
    if (std::find(exploded_.begin(), exploded_.end(), thing) != exploded_.end() && !COOP_MUT("explodes_twice")) return false;
    if (exploded_.size() >= 64) exploded_.erase(exploded_.begin());
    exploded_.push_back(thing);
    blast.number = next_number();
    blasts_.push_back(blast);
    counts_.blasts_told++;
    return true;
}

bool Core::launched_explodes(i32 object, const Pose& pose) {
    if (!in_session_) return true;
    const auto launch = std::find_if(launches_.begin(), launches_.end(), [&](const Launch& l) { return l.object == object; });
    // It was in the air already when the session began: nobody knows of it.
    if (launch == launches_.end()) return true;
    Blast blast;
    blast.item = launch->shot.gun;
    blast.enemy = launch->shot.enemy;
    blast.launch = launch->number;
    blast.pose = pose;
    launches_.erase(launch);
    return explodes(object, blast);
}

void Core::enemy_swings(rep::EntityId enemy, const Swing& swing) {
    if (!in_session_ || !host()) return;
    strikes_out_.emplace_back(enemy, swing).second.number = next_number();
    counts_.swings_told++;
}

void Core::crushed(const Capsule& capsule) {
    if (!in_session_) return;
    crushed_.push_back(capsule);
    crushed_.back().number = next_number();
}

// ---- the accounts

void Core::damage_by(rep::PeerId player, rep::EntityId enemy, float amount, bool bare) {
    bare &= !COOP_MUT("a_punch_counts_for_the_score");
    if (!in_session_ || !host() || player == self_ || player >= rep::kMaxPeers) return;
    HitResult* result = counting_;
    if (!result) {
        auto e = std::find_if(earned_by_others_.begin(), earned_by_others_.end(), [&](const Earned& x) { return x.player == player && x.enemy == enemy && x.result.bare == bare; });
        if (e == earned_by_others_.end()) e = earned_by_others_.insert(e, Earned{player, enemy, {}});
        result = &e->result;
    }
    result->bare = bare;
    if (result->damage.size() < kMostCalls) result->damage.push_back(amount);
}

void Core::dies(rep::EntityId enemy) {
    if (COOP_MUT("he_is_dead_before_he_is_hurt")) return;
    for (Earned& e : earned_by_others_)
        if (e.enemy == enemy) answer(e.player, e.enemy, e.result);
    std::erase_if(earned_by_others_, [&](const Earned& e) { return e.enemy == enemy; });
}

bool Core::credited(rep::EntityId enemy) const { return std::find(credited_.begin(), credited_.end(), enemy) != credited_.end(); }

void Core::credit_next_damage() {
    const auto [enemy, amount, bare] = earned_.front();
    earned_.pop_front();
    // The game reports no damage to the dead.
    if (credited(enemy) && !COOP_MUT("damage_after_the_kill")) return;
    std::erase(by_hand_, enemy);
    if (bare) by_hand_.push_back(enemy);
    const Applying mine(Applying::Credit::LocalPlayer);
    port_.credit_damage(enemy, amount, bare);
}

bool Core::with_bare_hand(rep::EntityId enemy) const { return std::ranges::find(by_hand_, enemy) != by_hand_.end(); }

bool Core::credits_kill(rep::EntityId enemy, rep::PeerId killer) {
    if (!in_session_ || host() || killer != self_) return false;
    if (credited(enemy) && !COOP_MUT("kill_counts_twice")) return false;
    // The answer to my last hit comes in the same frame as the death, and this call can come first.
    while (!earned_.empty() && !COOP_MUT("damage_after_the_kill")) credit_next_damage();
    credited_.push_back(enemy);
    return true;
}

// ---- what the others send

void Core::event(rep::EntityId about, rep::EventKind kind, Bytes bytes, rep::PeerId from, double time) {
    if (!in_session_ || from >= rep::kMaxPeers) return;
    const double said = time;
    // The host's time is everybody's, and nothing comes from later. What seems to has got the present time from the registry: it was said
    // while the host's clock stood still together with her machine.
    const bool of_the_absence = host() && from != self_ && said == port_.host_time();
    newest_[from] = std::max(newest_[from], said);
    time = std::min(COOP_MUT("counts_arrivals") ? port_.host_time() : time, port_.host_time());
    const auto read = [&](auto& message) {
        if (!decode(bytes, message)) {
            counts_.unreadable++;
            return false;
        }
        if (seen_[from].first(message.number)) return true;
        counts_.repeated++;
        return false;
    };
    switch (kind) {
        case game::kShot: {
            ShotQueue::Waiting w{from, about, time, {}};
            // Only the host has enemies. Where one of their grenades is says whoever has it.
            if (!read(w.shot) || ((w.shot.enemy != rep::kNoEntity || w.shot.launched) && w.shot.launch == 0 && from != rep::kHost)) break;
            if (rates_[from].shots.take(time)) queue_.add(std::move(w));
            else counts_.refused[size_t(Refusal::TooMany)]++;
            break;
        }
        case game::kBlast: {
            Blast b;
            if (!read(b)) break;
            const bool grenade = b.entity != rep::kNoEntity && b.enemy == rep::kNoEntity;  // not a drone
            if (grenade) port_.explosion_coming(b.entity);
            // Its entity has ended, or ends before its moment comes: a little later nobody knows that any more.
            explosions_.push_back({b, from, time, said, of_the_absence, grenade && !COOP_MUT("nobody_asks_whose_hand_it_was") ? port_.last_in_hand(b.entity) : rep::kNoPeer});
            break;
        }
        case game::kSwing: {
            Swing s;
            if (read(s) && from == rep::kHost) strikes_.push_back({about, s, time, said, false, {}, 0});
            break;
        }
        case game::kCapsule: {
            Capsule c;
            if (read(c)) capsules_.push_back({c, from});
            break;
        }
        case game::kPlayerHit:
            if (COOP_MUT("late_damage_is_dropped") && port_.host_time() - time > 1) break;
            take_player_hit(bytes, from, time);
            break;
        case game::kEnemyHit: take_enemy_hit(about, bytes, from, time, of_the_absence); break;
        case game::kObjectHit: take_drone_hit(about, bytes, from, time); break;
        case game::kHitResult: {
            HitResult r;
            if (read(r)) take_result(about, r);
            break;
        }
        default: break;
    }
}

void Core::take_player_hit(Bytes bytes, rep::PeerId from, double time) {
    PlayerHit h;
    const bool readable = decode(bytes, h);
    // The host says who it was; what comes from him has passed his checks.
    if (host() && !COOP_MUT("guests_say_who_they_are")) h.attacker = from;
    else if (from != rep::kHost) return;
    if (!readable || h.attacker >= rep::kMaxPeers) {
        counts_.unreadable++;
        return;
    }
    if (!seen_[h.attacker].first(h.number)) {
        counts_.repeated++;
        return;
    }
    if (host() && spares(h.attacker, h.victim) && !COOP_MUT("host_passes_on_what_is_forbidden")) return refuse(from, h.number, rep::kNoEntity, Refusal::Friend);
    if (host() && !COOP_MUT("host_believes_everything")) {
        Refusal r = check(h);
        if (r == Refusal::None && !rates_[from].hits.take(time, weight(h))) r = Refusal::TooMany;
        if (r != Refusal::None) return refuse(from, h.number, rep::kNoEntity, r);
    }
    if (h.victim == self_) {
        Incoming& in = incoming_.emplace_back();
        in.on = Incoming::On::Me;
        in.attacker = h.attacker;
        in.player = std::move(h);
    } else if (host()) {
        if (send(rep::kNoEntity, game::kPlayerHit, h, Audience::one(h.victim), Delivery::Ordered)) counts_.claims_passed++;
        else refuse(from, h.number, rep::kNoEntity, Refusal::Gone);
    }
}

void Core::take_enemy_hit(rep::EntityId enemy, Bytes bytes, rep::PeerId from, double time, bool of_the_absence) {
    if (!host()) return;
    EnemyHit h;
    if (!decode(bytes, h)) {
        counts_.unreadable++;
        return;
    }
    if (!seen_[from].first(h.number)) {
        counts_.repeated++;
        return;
    }
    Refusal r = check(h);
    if (r == Refusal::None && !rates_[from].calls.take(time, double(h.calls.size()))) r = Refusal::TooMany;
    if (r != Refusal::None) return refuse(from, h.number, enemy, r);
    Incoming& in = incoming_.emplace_back();
    in.on = Incoming::On::Enemy;
    in.attacker = from;
    in.about = enemy;
    in.enemy = std::move(h);
    in.said = time, in.heard = now_;
    in.of_the_absence = of_the_absence && !COOP_MUT("what_he_has_done_alone_is_lost");
}

void Core::take_drone_hit(rep::EntityId drone, Bytes bytes, rep::PeerId from, double time) {
    if (!host()) return;
    DroneHit h;
    if (!decode(bytes, h)) {
        counts_.unreadable++;
        return;
    }
    if (!seen_[from].first(h.number)) {
        counts_.repeated++;
        return;
    }
    Refusal r = check(h);
    if (r == Refusal::None && !rates_[from].hits.take(time)) r = Refusal::TooMany;
    if (r != Refusal::None) return refuse(from, h.number, drone, r);
    Incoming& in = incoming_.emplace_back();
    in.on = Incoming::On::Drone;
    in.attacker = from;
    in.about = drone;
    in.drone = std::move(h);
}

void Core::take_result(rep::EntityId about, const HitResult& r) {
    if (r.refusal != u8(Refusal::None)) {
        counts_.rejected[std::min<size_t>(r.refusal, size_t(Refusal::kCount) - 1)]++;
        return;
    }
    if (r.claim != 0) counts_.answered++;
    if (about == rep::kNoEntity) return;  // another player: the game has no account for that
    for (float amount : r.damage) earned_.push_back({about, amount, r.bare});
}

void Core::refuse(rep::PeerId attacker, u32 claim, rep::EntityId about, Refusal why) {
    counts_.refused[size_t(why)]++;
    HitResult r;
    r.claim = claim;
    r.refusal = u8(why);
    answer(attacker, about, r);
}

void Core::answer(rep::PeerId attacker, rep::EntityId about, HitResult& result) {
    result.number = next_number();
    send(about, game::kHitResult, result, Audience::one(attacker), Delivery::Ordered);
}

// ---- it happens here

void Core::update(double now) {
    now_ = now;
    // A hook of a function that threw has not said that it is over.
    acting_ = rep::kNoPeer;
    shot_ends();
    while (!scopes_.empty()) leave();
    known_.clear();
    entries_.clear();
    projectiles_.tidy(now);
    if (!in_session_) return;
    const Vec3 head = port_.my_eyes();
    head_step_ = distance(head, head_) < kFastestStep ? head - head_ : Vec3{};
    head_ = head;

    // Each claim is taken out before it is applied: if the game throws, it is over all the same, and the others get
    // their turn in the next frame.
    incoming_.insert(incoming_.begin(), std::make_move_iterator(later_.begin()), std::make_move_iterator(later_.end()));
    later_.clear();
    while (!incoming_.empty()) {
        Incoming in = incoming_.front();
        if (!COOP_MUT("failed_claim_comes_again")) incoming_.pop_front();
        const bool struck = in.on == Incoming::On::Enemy && (in.enemy.thing != rep::kNoEntity || in.enemy.fist != 0) && !in.of_the_absence;
        const led::Stroke counts = struck ? port_.stroke(in.enemy.thing, in.enemy.fist, in.about, in.attacker, in.said, now_ - in.heard) : led::Stroke::Counts;
        if (counts == led::Stroke::Later) {
            later_.push_back(std::move(in));
        } else if (counts == led::Stroke::Counts) {
            apply(in);
        } else {
            // The game of this machine has done it, or finds that he was not met. What it has cost him she hears from there.
            HitResult nothing;
            nothing.claim = in.enemy.number;
            answer(in.attacker, in.about, nothing);
        }
        if (COOP_MUT("failed_claim_comes_again")) incoming_.pop_front();
    }
    while (!earned_.empty()) credit_next_damage();
    show_waiting_shots();
    show_explosions();
    while (!capsules_.empty()) {
        const auto [capsule, from] = capsules_.front();
        capsules_.pop_front();
        const Applying others;
        port_.crush(capsule, from);
    }
    follow_strikes();
}

void Core::apply(const Incoming& in) {
    switch (in.on) {
        case Incoming::On::Me: return suffer(in.player);
        case Incoming::On::Enemy: return repeat_on_enemy(in.about, in.enemy, in.attacker);
        case Incoming::On::Drone: return repeat_on_drone(in.about, in.drone, in.attacker);
    }
}

void Core::suffer(const PlayerHit& h) {
    counts_.claims_applied++;
    if (!port_.in_play() && !COOP_MUT("dead_ones_are_hit")) return refuse(h.attacker, h.number, rep::kNoEntity, Refusal::NotInPlay);
    // It can have been switched off while this was on its way.
    if (spares(h.attacker, self_) && !COOP_MUT("what_is_on_its_way_hurts")) return refuse(h.attacker, h.number, rep::kNoEntity, Refusal::Friend);
    HitResult result;
    result.claim = h.number;
    const auto add = [&](const Harm& harm) {
        result.damage.push_back(harm.before - harm.after);
        result.health = harm.after;
        result.dead |= harm.dead;
    };
    // First what decides which limbs he loses if this is his last.
    const auto strain = [&] {
        for (int i = 0; i < puppet::kLinks; i++)
            if (const PlayerHit::Strain& s = h.strain[size_t(i)]; s.integrity > 0 || s.severed > 0) port_.strain_me(i, s.integrity, s.severed);
    };
    if (!COOP_MUT("strain_after_death")) strain();
    // The attacker has seen me a moment ago, perhaps while I was standing up. What he has hit of me counts, wherever it is now.
    std::array<PlayerHit::Bullets, size_t(kBoxes)> told;
    for (const PlayerHit::Bullets& b : h.bullets) {
        PlayerHit::Bullets here = b;
        into_world(my_part(b.part), here.contacts);
        std::array<PlayerHit::Bullets, size_t(kBoxes)> of_this_link;
        for (const Contact& c : here.contacts) {
            const Told t = told_of(b.part, c.at);
            of_this_link[size_t(t.box)].contacts.push_back(c);
            of_this_link[size_t(t.box)].contacts.back().at = t.at;
        }
        for (size_t box = 0; box < told.size(); box++) {
            PlayerHit::Bullets& some = of_this_link[box];
            if (some.contacts.empty()) continue;
            some.ammo = b.ammo, some.gun = b.gun, some.speed = b.speed;
            if (COOP_MUT("links_count_one_by_one")) add(port_.hit_me(Box(box), some, {h.attacker, rep::kNoEntity, b.gun}));
            else join(told[box], some);
        }
    }
    // What has gone through a hand hits the body last, and he falls by that.
    for (Box box : {Box::LeftHand, Box::RightHand, Box::Torso, Box::Head})
        if (const PlayerHit::Bullets& all = told[size_t(box)]; !all.contacts.empty()) add(port_.hit_me(box, all, {h.attacker, rep::kNoEntity, all.gun}));
    bool marked = h.marks.empty();
    for (const PlayerHit::Blow& b : h.blows) {
        PlayerHit::Blow here = b;
        const Told t = told_of(b.part, my_part(b.part).point(b.at));
        here.at = t.at;
        add(port_.strike_me(t.box, here, {h.attacker, rep::kNoEntity, b.weapon}, marked ? std::span<const puppet::Mark>{} : h.marks));
        marked = true;
    }
    if (!marked) port_.mark_me(h.marks);
    if (COOP_MUT("strain_after_death")) strain();
    answer(h.attacker, rep::kNoEntity, result);
}

void Core::repeat_on_enemy(rep::EntityId enemy, const EnemyHit& h, rep::PeerId attacker) {
    if (!port_.enemy_here(enemy)) return refuse(attacker, h.number, enemy, Refusal::Gone);
    counts_.claims_applied++;
    HitResult result;
    result.claim = h.number;

    struct Counting {
        HitResult*& now;
        rep::PeerId& acting;
        ~Counting() { now = nullptr, acting = rep::kNoPeer; }
    } counting{counting_, acting_};
    counting_ = &result;
    acting_ = attacker;
    const Applying others;
    const Culprit culprit{attacker, rep::kNoEntity, kNoItem, h.fist != 0};

    // Before the calls: a link that bursts cannot be painted any more.
    for (const puppet::Mark& m : h.marks)
        if (port_.link_here(enemy, m.link)) port_.paint(enemy, m);

    for (size_t begin = 0, end = 0; begin < h.calls.size(); begin = end) {
        const puppet::Hit* took = nullptr;
        for (; end < h.calls.size() && h.calls[end].stroke == h.calls[begin].stroke; end++)
            if (h.calls[end].leaf == puppet::Leaf::TookDamage) took = &h.calls[end];

        // What weakens a hit is known here only. The other calls of the stroke have parts of the same numbers.
        puppet::Hit weakened;
        const bool can_be_weakened = took && (took->blow == puppet::Blow::Bullet || took->blow == puppet::Blow::Blunt) && !COOP_MUT("protection_is_ignored");
        if (can_be_weakened) {
            weakened = *took;
            if (!port_.resist(enemy, culprit, weakened)) continue;
        }
        const auto share = [&](float puppet::Hit::*number) {
            return can_be_weakened && took->*number > 0 ? weakened.*number / (took->*number) : 1.0f;
        };
        // Without its link the stroke has hit nothing here, but he has lost the mustard all the same.
        const bool there = port_.link_here(enemy, h.calls[begin].link);
        for (size_t i = begin; i < end; i++) {
            puppet::Hit call = h.calls[i];
            if (!there && call.leaf != puppet::Leaf::DepleteMustard) continue;
            switch (call.leaf) {
                case puppet::Leaf::DamageIntegrity: call.amount *= share(&puppet::Hit::integrity); break;
                case puppet::Leaf::DepleteMustard: call.amount *= share(&puppet::Hit::mustard); break;
                case puppet::Leaf::AddBleeding: call.amount *= share(&puppet::Hit::bleeding); break;
                case puppet::Leaf::TookDamage: if (can_be_weakened) call = weakened; break;
                default: break;
            }
            port_.call(enemy, culprit, call);
        }
    }
    for (int hand = 0; hand < 2; hand++)
        if (h.on_weapon[size_t(hand)] > 0) port_.hit_weapon(enemy, hand, h.on_weapon[size_t(hand)]);
    // After the damage, as in the game. It works on whoever is down or dead as well.
    for (int what = 0; what < EnemyHit::kPushed; what++)
        if (const EnemyHit::Push& p = h.pushes[size_t(what)]; p != EnemyHit::Push{} && (what >= puppet::kLinks || port_.link_here(enemy, what))) port_.push(enemy, what, p.push, p.turn);
    answer(attacker, enemy, result);
}

void Core::repeat_on_drone(rep::EntityId drone, const DroneHit& h, rep::PeerId attacker) {
    Pose frame;
    if (!port_.piece_pose(drone, h.piece, frame)) return refuse(attacker, h.number, drone, Refusal::Gone);
    counts_.claims_applied++;
    DroneHit here = h;
    into_world(frame, here.contacts);
    here.at = frame.point(h.at);
    here.normal = frame.q * h.normal;
    const Applying others;
    port_.hit_drone(drone, here, {attacker, rep::kNoEntity, h.gun});
    HitResult result;
    result.claim = h.number;
    answer(attacker, drone, result);
}

// ---- pictures

void Core::show_waiting_shots() {
    const double host_time = port_.host_time();
    while (auto w = queue_.next([&](rep::PeerId from) { return Clock{port_.playback(from), host_time}; })) {
        if (w->shot.launched) fly(w->shot, w->from, w->time);
        if (w->shot.launch == 0) show(w->shot, w->gun, w->from, w->shot.enemy != rep::kNoEntity ? Tag::Shared : Tag::Ghost);
    }
    counts_.shots_missed = u32(queue_.missed());
}

/// What an enemy has launched: the first message or any later one makes the copy, the others put it where it is, the host's real one too.
/// Whoever grips it takes it from whoever has had it before, like any other thing. When two do that at once the smaller number counts.
void Core::fly(const Shot& shot, rep::PeerId from, double time) {
    const u32 first = shot.launch != 0 ? shot.launch : shot.number;
    if (std::find(burst_.begin(), burst_.end(), first) != burst_.end()) return;
    const Applying others;
    const auto known = std::find_if(launches_.begin(), launches_.end(), [&](const Launch& l) { return l.number == first; });
    if (known == launches_.end()) {
        const i32 copy = host() ? 0 : port_.launch(shot);  // the host's has exploded
        if (copy != 0) launches_.push_back({first, copy, now_, time, shot, from});
        return;
    }
    Launch& l = *known;
    const int grips = int(shot.grips) - int(l.shot.grips);
    const bool counts = from == l.mover ? grips >= 0 && time > l.seen : grips > 0 || (grips == 0 && from < l.mover);
    if (!counts || COOP_MUT("grenades_fly_alone") || (from != rep::kHost && COOP_MUT("grenades_are_only_the_hosts"))) return;
    if (port_.holds_launched(l.object)) {
        if (l.mover != self_) return;  // I have just gripped it, and say so with the next tick
        port_.let_go_of_launched(l.object);
    }
    if ((grips > 0 || from != l.mover) && !COOP_MUT("a_caught_grenade_is_still_the_enemys")) l.hand = from;
    l.mover = from;
    l.shot.grips = shot.grips;
    l.seen = time;
    l.since = now_;
    port_.move_launched(l.object, shot.flight);
}

/// An enemy aims at where the host shows me to him, and I see his shot later still: two delays in which I have gone on. Without
/// this whoever walks is as good as safe, and only the host is hit. The way back is the angle between the two places as seen
/// from the muzzle, so his own scatter and the lag of his arm stay. The game moves me after this and the bullet after me:
/// what counts is where the frame leaves me.
Quat Core::towards_me(const Shot& shot) const {
    if (shot.target != self_ || !port_.in_play() || COOP_MUT("shots_at_the_past")) return {};
    const Vec3 here = head_ + head_step_;
    // Who has got behind a wall meanwhile is safe there. It flies through the door in which he was seen.
    if (distance(shot.aimed, here) > kGoneOn || (!port_.in_sight(shot.muzzle, here) && !COOP_MUT("shots_around_corners"))) return {};
    return turn_between(shot.aimed - shot.muzzle, here - shot.muzzle);
}

void Core::show(const Shot& shot, rep::EntityId gun, rep::PeerId from, Tag tag) {
    const Applying others;
    counts_.shots_shown++;
    // A picture leaves the muzzle that is seen. Bullets that can hurt fly on the same line everywhere, but for whom they are
    // meant.
    Vec3 at = shot.muzzle, seen;
    if (tag == Tag::Ghost && port_.muzzle(gun, shot.barrel, seen) && distance(seen, shot.muzzle) < kMuzzleOff) at = seen;

    if (!shot.launched) {
        const bool enemys = shot.enemy != rep::kNoEntity;
        const Culprit culprit{enemys ? rep::kNoPeer : from, shot.enemy, shot.gun};
        spread_out(shot, tag != Tag::Ghost, velocities_);
        const Quat turn = towards_me(shot);
        for (Vec3 v : velocities_) {
            if (turn != Quat{}) v = turn * v;
            const Scope scope(tag);
            const u64 id = port_.fire(shot, at, v, culprit);
            // The hook has done this already; a picture that nobody knows would be a real bullet.
            if (!COOP_MUT("pictures_without_tag")) projectiles_.add(id, {tag, shot.ammo, shot.gun, length(v), culprit.player}, now_);
        }
    }
    if (host() && shot.loud && shot.enemy == rep::kNoEntity) port_.noise(shot.muzzle, from, shot.subsonic, shot.suppressed);
    port_.show_shot(shot, gun, from);
}

/// It happens now, whatever the clocks say.
void Core::show(const Blast& blast, rep::PeerId from) { explosions_.push_back({blast, from, 0, COOP_MUT("explosions_of_others_are_old") ? 0 : port_.host_time(), false}); }

double Core::age(rep::PeerId from, double said) const { return std::max({port_.host_time(), port_.playback(from), newest_[from]}) - said; }

void Core::show_explosions() {
    const double host_time = port_.host_time();
    for (size_t i = 0; i < explosions_.size();) {
        Explosion e = explosions_[i];
        // It may be late, but it happens; and not before the shot, the throw that has led to it is seen here. What has happened while my
        // player was away hurts him no more. For a guest it is over; the host still has to say what it does to enemies and things.
        const bool missed = (e.of_the_absence || age(e.from, e.said) > kWasAway) && !COOP_MUT("explosions_wait_for_him"), over = missed && !host();
        if (!over && moment(e.time, {port_.playback(e.from), host_time}, kForever) == Moment::NotYet) {
            i++;
            continue;
        }
        if (e.asked < 0) e.asked = now_;
        explosions_.erase(explosions_.begin() + std::ptrdiff_t(i));
        auto launch = std::find_if(launches_.begin(), launches_.end(), [&](const Launch& l) { return l.number == e.blast.launch; });
        const i32 copy = e.blast.launch != 0 && launch != launches_.end() ? launch->object : 0;

        const Applying others;
        const Scope fragments(Tag::Shared);
        const bool enemys = e.blast.enemy != rep::kNoEntity || e.blast.launch != 0;
        if (missed && host()) port_.spare_me(kSpared);
        if (over) {
            counts_.blasts_lost++;
        } else if (port_.explode(e.blast, {enemys ? rep::kNoPeer : e.from, e.blast.enemy, e.blast.item}, e.hand)) {
            counts_.blasts_shown++;
        } else if (now_ - e.asked < kExplosionWaits) {
            explosions_.insert(explosions_.begin() + std::ptrdiff_t(i), e);
            i++;
            continue;
        } else {
            counts_.blasts_lost++;
        }
        if (e.blast.launch != 0) {
            if (burst_.size() >= 64) burst_.erase(burst_.begin());
            burst_.push_back(e.blast.launch);
        }
        if (copy != 0) {
            launches_.erase(launch);
            port_.remove_launched(copy);
        }
    }
    for (size_t i = 0; i < launches_.size();) {
        if (now_ - launches_[i].since < kLongestLaunch) {
            i++;
            continue;
        }
        const i32 object = launches_[i].object;
        launches_.erase(launches_.begin() + std::ptrdiff_t(i));
        if (!host()) port_.remove_launched(object);
    }
}

// ---- enemies' blows on my player

void Core::follow_strikes() {
    if (strikes_.empty()) return;
    const double playback = port_.playback(rep::kHost), shown = playback > 0 ? playback : port_.host_time();
    for (size_t i = 0; i < strikes_.size();) {
        Strike& s = strikes_[i];
        const double when = shown - s.start;
        // A look at the weapon shortly before it begins to hurt: then its speed is known.
        if (when < s.swing.from - 0.05 && age(rep::kHost, s.said) < kWasAway) {
            i++;
            continue;
        }
        const bool over = when > s.swing.to, missed = age(rep::kHost, s.said) > s.swing.to + kWasAway && !COOP_MUT("explosions_wait_for_him");
        if (missed || (over && s.tested) || strike_lands(s, when) || over) strikes_.erase(strikes_.begin() + std::ptrdiff_t(i));
        else i++;
    }
}

bool Core::strike_lands(Strike& s, double when) {
    Stick blade;
    if (!port_.in_play() || !port_.blade(s.swing.weapon, s.swing.item, blade)) return false;
    const bool moved = s.last_at != 0;
    const Stick before = moved ? s.last : blade;
    const double passed = moved ? when - s.last_at : 0;
    s.last = blade;
    s.last_at = when;
    if (when < s.swing.from) return false;
    s.tested = true;

    // It can go a hand's breadth in one frame, and much more in a hitch: look in between, too.
    constexpr int kSteps = 6;
    for (int step = COOP_MUT("blade_jumps") ? kSteps : 1; step <= kSteps; step++) {
        const float t = float(step) / kSteps;
        const Stick at{lerp(before.a, blade.a, t), lerp(before.b, blade.b, t), blade.radius};
        const auto struck = struck_by(at);
        if (!struck) continue;
        const Stick box = stick_of(struck->box, port_.my_box(struck->box));
        PlayerHit::Blow blow;
        blow.weapon = s.swing.item;
        blow.amount = s.swing.amount;
        blow.at = struck->at.value_or(nearest_in(box, at.middle()));  // as SosigHands.Hand.EvaluateMeleeSwing finds it
        blow.direction = passed > 0 ? (blade.middle() - before.middle()) / float(passed) : normalized(box.middle() - at.middle());
        counts_.swings_hit++;
        port_.strike_me(struck->box, blow, {rep::kNoPeer, s.enemy, s.swing.item}, {});
        port_.blade_sound(s.swing.weapon, s.swing.item);
        return !COOP_MUT("swing_hits_all_the_time");
    }
    return false;
}

// ---- what my player has done goes out

template <class M>
bool Core::send(rep::EntityId about, rep::EventKind kind, const M& message, Audience to, Delivery delivery) {
    bytes_.clear();
    encode(message, bytes_);
    return port_.send(about, kind, bytes_, to, delivery);
}

void Core::late(bool network_tick) {
    shot_ends();
    known_.clear();
    entries_.clear();
    if (!in_session_) return;

    for (const auto& [gun, shot] : shots_)
        if (send(gun, game::kShot, shot, Audience::others(), Delivery::Loose)) counts_.shots_sent++;
    shots_.clear();
    // Explosions and blows hurt: they may come late, but they must come.
    for (const Blast& b : blasts_) send(rep::kNoEntity, game::kBlast, b, Audience::others(), COOP_MUT("blasts_get_lost") ? Delivery::Loose : Delivery::Ordered);
    blasts_.clear();
    for (const auto& [enemy, swing] : strikes_out_) send(enemy, game::kSwing, swing, Audience::others(), Delivery::Ordered);
    strikes_out_.clear();
    for (const Capsule& c : crushed_) send(rep::kNoEntity, game::kCapsule, c, Audience::others(), Delivery::Loose);
    crushed_.clear();

    send_player_hits(network_tick);

    for (OnDrone& d : on_drones_) {
        d.hit.number = next_number();
        if (const Refusal r = check(d.hit); r != Refusal::None) {
            counts_.rejected[size_t(r)]++;
            COOP_WARN("combat: my own hit on a drone makes no sense: %s", name_of(r));
        } else if (send(d.drone, game::kObjectHit, d.hit, Audience::host(), Delivery::Ordered)) {
            counts_.claims_sent++;
        }
    }
    on_drones_.clear();

    if (!network_tick) return;
    send_flights();
    for (Earned& e : earned_by_others_) answer(e.player, e.enemy, e.result);
    earned_by_others_.clear();
    cuts_.stayed(now_, [&](rep::EntityId enemy, rep::EntityId thing, std::span<const puppet::Hit> strokes) { batch_on(enemy, thing).add(strokes); });
    for (auto& [enemy, thing, fist, batch] : on_enemies_) {
        if (batch.empty()) continue;
        EnemyHit h;
        batch.take(h);
        h.number = next_number();
        h.thing = thing, h.fist = fist;
        if (!h.marks.empty() && !COOP_MUT("marks_of_no_claim_stay")) port_.painted(enemy, h.marks);
        // Somebody else has it since then, and what it does is his affair, also that it is in there still.
        if (thing != rep::kNoEntity && !port_.is_mine(thing) && !COOP_MUT("what_he_has_lost_strikes_on")) continue;
        if (const Refusal r = check(h); r != Refusal::None) {
            counts_.rejected[size_t(r)]++;
            COOP_WARN("combat: my own hit on an enemy makes no sense: %s", name_of(r));
        } else if (send(enemy, game::kEnemyHit, h, Audience::host(), Delivery::Ordered)) {
            counts_.claims_sent++;
        }
    }
    on_enemies_.clear();
}

/// Where a launched grenade is says the host, until somebody grips it, and then he. What flies or lies goes on by itself for a moment.
/// A hand does not, so that is told with every tick, the last time when it has let go.
void Core::send_flights() {
    const bool now_and_then = ++ticks_ % kFlightTicks == 0;
    std::erase_if(launches_, [&](Launch& l) {
        const bool was_held = std::exchange(l.held, port_.holds_launched(l.object));
        if (l.held && l.mover != self_) l.mover = self_, l.shot.grips++, port_.free_launched(l.object);
        if (l.held) l.hand = self_;
        if (l.mover != self_ || !(l.held || was_held || now_and_then)) return false;
        Shot now = l.shot;
        if (!port_.flight_of(l.object, now.flight)) return true;
        now.flight.held = l.held && !COOP_MUT("hands_push_it_away");
        now.launch = l.number;
        now.number = next_number();
        send(rep::kNoEntity, game::kShot, now, Audience::others(), Delivery::Loose);
        return false;
    });
}

void Core::send_player_hits(bool network_tick) {
    for (int v = 0; v < rep::kMaxPeers; v++) {
        const rep::PeerId victim = rep::PeerId(v);
        PlayerHit& h = on_players_[size_t(v)];
        puppet::MarkBatch& marks = marks_on_players_[size_t(v)];
        // Damage goes at once. What a blade that is inside does further waits for the tick.
        if (!network_tick && h.bullets.empty() && h.blows.empty()) continue;
        const auto painted = marks.marks();
        h.marks.assign(painted.begin(), painted.begin() + std::ptrdiff_t(std::min(painted.size(), kMostMarks)));
        // Whatever becomes of the claim, also when it never leaves this machine: marks that do not come back as his wounds go again. The hole where a blade came out is ours
        // and not the game's: it is not painted here yet, and comes with his wounds.
        here_.clear();
        for (const puppet::Mark& mark : painted)
            if (!(mark.bleeding > 0) || COOP_MUT("who_stabs_sees_no_hole")) here_.push_back(mark);
        if (!here_.empty() && !COOP_MUT("marks_of_no_claim_stay")) port_.painted(victim, here_);
        marks.clear();
        if (h.empty()) continue;
        h.number = next_number();
        h.attacker = self_;
        h.victim = victim;
        Refusal r = check(h);
        if (r == Refusal::None && host() && !rates_[self_].hits.take(port_.host_time(), weight(h))) r = Refusal::TooMany;
        if (r != Refusal::None) {
            counts_.rejected[size_t(r)]++;
            COOP_WARN("combat: my own hit on a player makes no sense: %s", name_of(r));
        } else if (send(rep::kNoEntity, game::kPlayerHit, h, Audience::one(host() ? victim : rep::kHost), Delivery::Ordered)) {
            counts_.claims_sent++;
            tell_of_bullets(victim, h);
        }
        h.clear();
    }
}

}  // namespace coop::combat
