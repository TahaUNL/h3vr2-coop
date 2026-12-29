#include "game/bodies/cast.hpp"

#include "base/hash.hpp"
#include "base/log.hpp"
#include "base/mutation.hpp"
#include "game/schema.hpp"

namespace coop::bodies {

using puppet::kLinks;
using puppet::Links;
using puppet::Motions;

namespace {

constexpr int kPaintPerFrame = 8;
constexpr int kHolesNamed = 8;    // in the log, of one message: whoever comes late can hear of 64
constexpr float kNearMirror = 6;  // metres from the box: his image is built, long before it is needed
constexpr double kLands = 0.4;    // seconds: out of a tube he falls some seventy centimetres
constexpr float kFalls = 6;       // m/s: and is not faster than that
constexpr float kArm = 1.2f, kOverhead = 0.6f;  // metres from his eyes, and above them: no wrist gets further
constexpr float kHandSettles = 0.05f;           // seconds

/// Which life the body that a tube lets out will have. It can begin to come before he is up again.
u8 life_to_come(const LifeState& life) { return u8(life.number + (life.life == Life::Dead || life.life == Life::Waiting)); }

/// His wrists when his arms hang down.
Pose hanging(const Pose& body, int hand) { return body * Pose{{hand == local::kLeft ? -0.25f : 0.25f, -0.75f, 0.05f}, {}}; }
constexpr float kHearsSteps = 25; // metres. The game's step is silent from 20 on

/// Nothing starts to fly because a picture has jumped.
void calm(Motions& motions) {
    constexpr float kMostSpeed = 12, kMostSpin = 12;
    for (puppet::Motion& m : motions) {
        if (const float speed = length(m.velocity); !(speed <= kMostSpeed)) m.velocity = finite(m.velocity) ? m.velocity * (kMostSpeed / speed) : Vec3{};
        if (const float spin = length(m.spin); !(spin <= kMostSpin)) m.spin = finite(m.spin) ? m.spin * (kMostSpin / spin) : Vec3{};
    }
}

/// How he moved when he died, as he has told it himself. As he is seen here he may stand already: his last steps come before
/// the word of his death.
Motions last_motions(const Playback& playback, float tall) {
    BodySample from, to;
    const float seconds = playback.last_step(from, to);
    if (COOP_MUT("nobody_dies_walking")) return {};
    return motions_between(puppet::body_links({from.eyes, from.feet, from.yaw, tall}), puppet::body_links({to.eyes, to.feet, to.yaw, tall}), seconds);
}

}  // namespace

Outfit seen_on(Figure::As as, const Outfit& outfit) {
    Outfit seen = outfit;
    if (!COOP_MUT("belt_is_seen")) seen[local::kBelt] = local::kNothing;
    if (as == Figure::As::Own)
        for (int i = 0; i < local::kWornSlots; i++)
            if (i != local::kOutfit && i != local::kChest && !COOP_MUT("a_hat_before_my_eyes")) seen[size_t(i)] = local::kNothing;
    if (as == Figure::As::Image) std::swap(seen[local::kLeftGlove], seen[local::kRightGlove]);
    return seen;
}

// ---- Corpse

Corpse::Corpse(std::unique_ptr<Figure> figure, const LifeState& death, const Motions& motions, float tall, double now, u64 seed)
    : figure_(std::move(figure)), clock_(now, seed) {
    Motions falls = motions;
    if (!COOP_MUT("falls_without_push")) add_push(falls, death.push);
    calm(falls);
    figure_->fall(falls, tall);
    for (int i = 0; i < kLinks; i++)
        if (death.exploded >> i & 1) burst(i, 1);
    for (int i = 1; i < kLinks; i++)
        if (death.severed >> i & 1 && there_ >> i & 1) figure_->sever(i), cut_ |= u8(1 << i);
}

void Corpse::burst(int link, float force) {
    if (!(there_ >> link & 1)) return;
    there_ &= u8(~(1 << link));
    if (there_ && !COOP_MUT("clean_stumps")) figure_->paint(puppet::stump_of(link), false);
    figure_->burst(link, force);
}

bool Corpse::update(double now) {
    if (figure_->gone()) return false;
    for (int link; (link = clock_.burst(now, there_)) >= 0;) burst(link, 0);
    return there_ != 0;
}

void Corpse::struck() {
    if (figure_->gone()) return;
    for (const puppet::Hit& hit : figure_->hits()) {
        if (hit.leaf == puppet::Leaf::DamageIntegrity) limbs_.strain(hit.link, hit.amount, 0);
        if (hit.leaf == puppet::Leaf::PartiallySever) limbs_.strain(hit.link, 0, hit.amount);
    }
    const u8 exploded = limbs_.exploded() & there_, severed = limbs_.severed() & there_ & ~cut_;
    for (int i = 0; i < kLinks; i++) {
        if (exploded >> i & 1) burst(i, 1);
        else if (severed >> i & 1) figure_->sever(i), cut_ |= u8(1 << i);
    }
}

// ---- from the registry

void Cast::look(const rep::Entity& e, bool first) {
    for (rep::FieldId field : {game::player_state::kLife, game::player_state::kHealth, game::player_state::kOutfit, game::player_state::kPowers, game::player_state::kTall})
        if (!e.state(field).empty()) state_changed(e, field);
    state_changed(e, game::player_state::kMarks);
    if (first) e.each_stream([&](rep::FieldId field, Bytes, double) { streamed(e, field); });
}

void Cast::spawned(const rep::Entity& e) {
    if (e.owner >= others_.size()) return;
    std::unique_ptr<Other>& o = others_[e.owner];
    const bool first = !o || o->entity != e.id;
    if (first) {
        ends(o);
        o = std::make_unique<Other>(stage_, e.owner, e.id);
    }
    look(e, first);
    list();
}

void Cast::despawned(const rep::Entity& e) {
    for (auto& o : others_)
        if (o && o->entity == e.id) ends(o);
    list();
}

void Cast::state_changed(const rep::Entity& e, rep::FieldId field) {
    if (e.owner >= others_.size() || !others_[e.owner] || others_[e.owner]->entity != e.id) return;
    Other& o = *others_[e.owner];
    const Bytes value = e.state(field);
    switch (field) {
        case game::player_state::kLife: read(value, o.life); break;
        case game::player_state::kHealth: read_health(value, o.health); break;
        case game::player_state::kOutfit: read(value, o.outfit); break;
        case game::player_state::kPowers: read(value, o.condition); break;
        case game::player_state::kTall: read_tall(value, o.tall); break;
        case game::player_state::kMarks: {
            o.image.marks.read(value);
            if (!o.body.marks.read(value)) break;
            int holes = 0;
            o.body.marks.each_new_hole([&](const puppet::Mark& hole) {
                if (++holes <= kHolesNamed) COOP_INFO("bodies: player %d says that he has a hole: %s", int(o.peer), puppet::in_words(hole).c_str());
            });
            if (holes > kHolesNamed) COOP_INFO("bodies: player %d says that he has %d holes more", int(o.peer), holes - kHolesNamed);
            break;
        }
        default: break;
    }
    list();
}

void Cast::streamed(const rep::Entity& e, rep::FieldId field) {
    if (e.owner >= others_.size() || !others_[e.owner] || others_[e.owner]->entity != e.id) return;
    Playback& playback = others_[e.owner]->playback;
    const Bytes value = e.stream(field);
    const double time = e.stream_time(field);
    switch (field) {
        case game::player_stream::kBody:
            if (BodySample s; read(value, s)) playback.body(time, s);
            break;
        case game::player_stream::kLeftHand:
        case game::player_stream::kRightHand:
            if (HandSample s; read(value, s)) playback.hand(field - game::player_stream::kLeftHand, time, s);
            break;
        case game::player_stream::kLeftFingers:
        case game::player_stream::kRightFingers:
            if (local::Fingers f; read(value, f)) playback.fingers(field - game::player_stream::kLeftFingers, time, f);
            break;
        default: break;
    }
}

void Cast::resynced(rep::Replicator& registry, rep::PeerId self) {
    for (auto& o : others_)
        if (o && !registry.find(o->entity)) ends(o);
    registry.each(game::kPlayer, [&](rep::Entity& e) {
        if (e.owner != self) spawned(e);
    });
    list();
}

void Cast::nobody() {
    for (auto& o : others_) ends(o);
    list();
}

void Cast::scene_leaving() {
    put_away_who_ended();
    for (auto& o : others_)
        if (o) put_away(*o);
    corpses_.clear();
    scene_ = false;
    list();
}

void Cast::ends(std::unique_ptr<Other>& o) {
    if (o) ended_.push_back(std::move(o));
}

/// Takes everything of him out of the scene; what is known about him stays.
void Cast::put_away(Other& o) {
    o.body.place.drop();
    o.image.place.drop();
    o.shown = o.mirrored = false;
    attempt(stage_, "a player who is gone", [&] { stage_.forget(o.peer); });
}

void Cast::put_away_who_ended() {
    for (auto& o : ended_) put_away(*o);
    ended_.clear();
}

// ---- every frame

void Cast::update(double now, float dt, rep::Replicator* registry, const local::Player& me) {
    put_away_who_ended();
    for (auto& o : others_) {
        if (!o) continue;
        // Everything goes through the host. When he is away, nothing is heard of anybody.
        o->silent = registry && (registry->silent(o->peer) || (registry->silent(rep::kHost) && !COOP_MUT("host_away_is_only_he")));
        if (now >= o->alone_until && !attempt(stage_, "body of a player", [&] { show(*o, now, dt, registry, me); })) {
            put_away(*o);
            o->troubles = std::min(o->troubles + 1, 6);
            o->alone_until = now + double(1 << o->troubles);
        } else if (o->troubles > 0 && now > o->alone_until + 60) {
            o->troubles = 0;
        }
    }
    list();
    for (size_t i = 0; i < corpses_.size();) {
        bool stays = false;
        attempt(stage_, "corpse of a player", [&] { stays = corpses_[i].update(now); });
        if (stays) i++;
        else corpses_.erase(corpses_.begin() + std::ptrdiff_t(i));
    }
}

void Cast::late(double) {
    for (size_t i = 0; i < corpses_.size(); i++) attempt(stage_, "corpse of a player", [&] { corpses_[i].struck(); });
}

void Cast::show(Other& o, double now, float dt, rep::Replicator* registry, const local::Player& me) {
    const bool was_there = o.pictured;
    const float was_at = o.picture.eyes.p.y;
    o.pictured = registry && o.playback.show(registry->playback(o.peer), o.life.number, o.peer, stage_, dt, o.picture);
    const std::optional<scene::Birth> birth = stage_.birth(o.peer);
    if (std::exchange(o.comes, birth.has_value()) && !birth) o.lands_at = now + kLands;
    if (birth) o.opening = birth->exit.p.y;
    if (o.pictured) {
        o.seen = true;
        Vec3 told[local::kHands];
        for (int h = 0; h < local::kHands; h++) told[h] = o.picture.wrist[h].p;
        const bool falls = birth || now < o.lands_at;
        if (falls) pull_out(o, was_there && !o.picture.jumped ? was_at - kFalls * dt : -1e9f), keep_his_hands(o, dt);
        const bool anew = o.picture.jumped || !was_there;
        const puppet::Stance stance{o.picture.eyes, o.picture.feet.y, o.picture.yaw, COOP_MUT("all_are_as_tall_as_the_figure") ? puppet::kStandingEyes : o.growing.follow(o.tall, dt, anew)};
        o.links = puppet::body_links(stance);
        o.swing.apply(o.links, dt, anew);
        // What one sees is what one hits.
        o.shapes.links = COOP_MUT("shapes_do_not_sway") ? puppet::body_links(stance) : o.links;
        o.boxes = game_boxes(o.picture.eyes, o.picture.room_floor, o.picture.wrist);
        for (int h = 0; h < local::kHands; h++) o.shapes.hand[h] = o.boxes.hand[h];
        if (birth) let_out(o, *birth);
        for (int h = 0; h < local::kHands; h++) o.moved[h] = o.picture.wrist[h].p - told[h];
    } else if (birth) {
        let_out(o, *birth);
    }

    FigurePlace::Wish wish{scene_ && me.there, Figure::As::Other, o.peer, o.entity, seen_on(Figure::As::Other, o.outfit)};
    wish.urgency = o.pictured ? 3 - distance(o.picture.eyes.p, me.eyes.p) / 5 : 0;
    if (o.body.place.update(wish, now)) {
        o.body.marks.repaint();
        o.body.bleeding.stop();
        o.shown = false;
    }

    // He has died, and his body was to be seen here in that life: it falls where it stands. If not, there is nothing
    // to fall; what others have seen lie down is not shown to who comes later.
    const bool stood_here = o.shown && o.shown_life == o.life.number && o.body.place.figure();
    if (o.life.life == Life::Dead && stood_here && !COOP_MUT("nobody_falls")) die(o, now);

    draw(o, now, dt, me);
    draw_image(o, now, dt, me);
    walk(o, now, dt, me);
}

/// Whoever plays sitting hangs in the tube with his head in it, and the game pulls him down by up to half a metre as soon as it has let him go. Here he
/// comes out as far as everybody else from the beginning. After such a step his picture goes on too far for a frame when the next sample is late:
/// `lowest` is as far down as he can be who has fallen since the last one.
void Cast::pull_out(Other& o, float lowest) {
    const float eyes = o.picture.eyes.p.y;
    float up = 0;
    if (!COOP_MUT("hangs_with_his_head_in_it")) up = std::min(o.opening - puppet::kEyesBelow - eyes, 0.0f);
    if (!COOP_MUT("falls_too_far")) up = std::max(up, lowest - eyes);
    for (Vec3* at : {&o.picture.eyes.p, &o.picture.feet, &o.picture.wrist[0].p, &o.picture.wrist[1].p}) at->y += up;
}

/// The game puts him into the tube from above, and then his hands can lie on top of it, until he has fallen so far that they are let go.
/// Nobody's arms are that long.
void Cast::keep_his_hands(Other& o, float dt) {
    const Pose body{o.picture.eyes.p, axis_angle({0, 1, 0}, o.picture.yaw)};
    for (int h = 0; h < local::kHands; h++) {
        Pose& wrist = o.picture.wrist[h];
        const bool there = (distance(wrist.p, body.p) < kArm && wrist.p.y < body.p.y + kOverhead) || COOP_MUT("his_hands_stay_on_the_tube");
        o.limp[h] = there ? o.limp[h] * std::exp(-dt / kHandSettles) : 1;
        wrist = lerp(wrist, hanging(body, h), o.limp[h]);
    }
}

void Cast::let_out(Other& o, const scene::Birth& birth) {
    const Pose eyes{birth.exit.p - Vec3{0, puppet::kEyesBelow, 0}, yaw_towards(birth.exit.q * Vec3{0, 0, 1})};
    if (!o.pictured || life_to_come(o.life) != o.life.number) {
        // How he hangs there he has not said yet. It is not to be seen before his head comes, and then his hands turn to where he has them.
        o.growing.follow(o.tall, 0, true);
        o.links = puppet::body_links({eyes, eyes.p.y - o.growing.now(), 0, o.growing.now()});
        for (int h = 0; h < local::kHands; h++) o.picture.wrist[h] = hanging(eyes, h), o.limp[h] = COOP_MUT("his_hands_turn_at_once") ? 0.0f : 1.0f;
    }
    const float tall = COOP_MUT("all_are_born_alike") ? puppet::kStandingEyes : o.growing.now();
    for (int h = 0; h < local::kHands; h++) o.picture.wrist[h] = puppet::let_out(o.picture.wrist[h], hanging(eyes, h), birth.exit, birth.out, tall);
    o.links = puppet::let_out(o.links, birth.exit, birth.out, tall, mix64(u64(o.entity) << 8 | life_to_come(o.life)));
}

void Cast::draw(Other& o, double now, float dt, const local::Player& me) {
    Figure* figure = o.body.place.figure();
    const bool on_his_feet = o.pictured && (o.life.life == Life::Alive || o.life.life == Life::Leaving);
    const bool visible = figure && (on_his_feet || o.comes) && !stage_.hides(o.peer);

    if (figure) {
        // The wounds that are known are those of the life that is told.
        if (o.life.life != Life::Dead && !(o.comes && life_to_come(o.life) != o.life.number)) paint(o.body, now, false, Figure::As::Other);
        o.body.bleeding.advance(dt);
        if (visible) {
            figure->pose(o.links, o.picture.wrist, o.picture.fingers, false);
            figure->pale(o.silent);
            figure->solid(!o.comes || COOP_MUT("he_is_hit_in_the_tube"));
        }
        figure->show(visible && !too_close(o.links, me.eyes.p));
    }
    o.shown = visible;
    if (visible) o.shown_life = o.comes ? life_to_come(o.life) : o.life.number;

    const bool stands = visible && o.life.life == Life::Alive && (!o.comes || COOP_MUT("he_is_hit_in_the_tube"));
    const bool solid = stands && (!o.silent || COOP_MUT("who_is_away_is_solid"));
    stage_.shapes(o.peer, o.entity, solid ? &o.shapes : nullptr);
    stage_.boxes(o.peer, solid ? &o.boxes : nullptr);
    // (Whoever is dead and walks about unseen goes through everybody.)
    stage_.block(o.peer, blocker(me.feet, o.picture.feet, o.picture.eyes.p.y, solid && (me.alive || COOP_MUT("a_watcher_bumps_into_people"))));
    Tag tag;
    const bool named = stands && now >= o.lands_at;
    if (named) tag = {tag_place(o.picture.eyes.p, me.eyes.p), o.health, o.condition.in_menu, o.silent};
    stage_.tag(o.peer, named ? &tag : nullptr);
}

/// One hears him walk where his feet are drawn.
void Cast::walk(Other& o, double now, float dt, const local::Player& me) {
    const bool landed = now >= o.lands_at || COOP_MUT("walks_while_he_falls");
    const bool walks = o.shown && o.life.life == Life::Alive && !o.comes && landed && !o.silent && !o.condition.in_menu && !o.picture.jumped;
    if (!walks && !COOP_MUT("ghosts_walk")) return o.steps.stop();
    float intensity = 0, pitch = 0;
    if (!o.steps.next(o.picture.eyes, dt, intensity, pitch)) return;
    const Vec3 foot = o.links[puppet::kLowerLegs].p;
    if (!(distance(foot, me.eyes.p) < kHearsSteps)) return;
    // He does not say whether he stands on something: a jump, a ladder, a fall.
    attempt(stage_, "a step", [&] {
        if (stage_.ground_below(o.picture.feet) || COOP_MUT("steps_in_the_air")) stage_.step(foot, intensity, pitch);
    });
}

void Cast::draw_image(Other& o, double now, float dt, const local::Player& me) {
    const Mirror* mirror = scene_ && me.there ? stage_.mirror() : nullptr;
    const bool near = mirror && o.seen && mirror->box.contains(o.picture.eyes.p, o.image.place.figure() ? kNearMirror + 2 : kNearMirror);
    FigurePlace::Wish wish{near, Figure::As::Image, o.peer, rep::kNoEntity, seen_on(Figure::As::Image, o.outfit)};
    if (o.image.place.update(wish, now)) o.image.marks.repaint();
    Figure* image = o.image.place.figure();
    o.mirrored = image && o.shown && !o.comes && seen_in_mirror(mirror->box, mirror->on, o.picture.eyes.p, o.mirrored);
    if (!image) return;
    paint(o.image, now, false, Figure::As::Image);
    o.image.bleeding.advance(dt);
    if (o.mirrored) {
        Links links;
        for (size_t i = 0; i < links.size(); i++) links[i] = puppet::mirrored(mirror->plane, o.links[i]);
        Pose wrists[local::kHands];
        local::Fingers fingers[local::kHands];
        for (int h = 0; h < local::kHands; h++) {
            const int other = COOP_MUT("image_keeps_its_hands") ? h : 1 - h;  // his left hand is the right one of the image
            wrists[h] = puppet::mirrored(mirror->plane, o.picture.wrist[other]);
            for (size_t i = 0; i < fingers[h].size(); i++) fingers[h][i] = puppet::mirrored_joint(o.picture.fingers[other][i]);
        }
        image->pose(links, wrists, fingers, false);
        image->pale(o.silent);
    }
    image->show(o.mirrored);
}

void Cast::paint(Body& body, double now, bool all, Figure::As as) {
    if (Figure* figure = body.place.figure()) paint(*figure, body.marks, body.bleeding, now, all, as);
}

bool Cast::paint(Skin& skin, puppet::MarkView& marks, puppet::Bleeding& bleeding, double now, bool all, Figure::As as) {
    // An image stands there as the mirror has him, but its sides are its own: what is on his right is on its left.
    const auto on_it = [&](puppet::Mark mark) {
        if (as == Figure::As::Image && !COOP_MUT("wounds_change_sides_in_the_mirror")) mark.at.x = -mark.at.x, mark.to.x = -mark.to.x;
        return mark;
    };
    for (int i = 0; all || i < kPaintPerFrame; i++) {
        const puppet::MarkView::Work work = marks.next(now);
        // My eyes are in my own head, less below its skin than a wound dents it. And what splashes and runs there would be all that I see.
        if (as == Figure::As::Own && work.mark && work.mark->link == puppet::kHead && !COOP_MUT("mustard_in_my_eyes")) continue;
        switch (work.what) {
            case puppet::MarkView::Work::Nothing: return true;
            case puppet::MarkView::Work::Wipe:
                skin.wipe();
                bleeding.stop();
                continue;
            case puppet::MarkView::Work::Paint: skin.paint(on_it(*work.mark), work.fresh); break;
            case puppet::MarkView::Work::Bleed: break;
        }
        if (work.fresh && work.mark->bleeding > 0) {
            bleeding.add(work.mark->bleeding);
            skin.bleed(on_it(*work.mark), bleeding.rate());
        }
    }
    return false;
}

void Cast::die(Other& o, double now) {
    // The wounds of the blow that killed him came together with his death. They have to be on the skin before a link
    // bursts, because nothing can be painted on what is not there.
    if (!COOP_MUT("falls_before_it_is_painted")) paint(o.body, now, true, Figure::As::Other);
    o.shown = false;
    const float tall = COOP_MUT("falls_as_tall_as_he_will_be") ? o.tall : o.growing.now();
    Figure* figure = o.body.place.figure();
    figure->pose(puppet::joined(o.links, tall), o.picture.wrist, o.picture.fingers, false);
    // My eyes may have been in him, or nothing was heard of him. From now on he stays as he is.
    if (!COOP_MUT("falls_grey")) figure->pale(false);
    if (!COOP_MUT("falls_unseen")) figure->show(true);
    add_corpse(Corpse(o.body.place.take(), o.life, last_motions(o.playback, tall), tall, now, mix64(u64(o.entity) << 8 | o.life.number)), now);
}

void Cast::add_corpse(Corpse corpse, double now) {
    // With ten seconds between two deaths there are never more than three of each player.
    constexpr size_t kMost = 3 * rep::kMaxPeers;
    corpses_.push_back(std::move(corpse));
    for (size_t i = 0; i + kMost < corpses_.size(); i++) corpses_[i].end(now);
}

void Cast::list() {
    listed_count_ = 0;
    for (const auto& o : others_) {
        if (!o) continue;
        RemotePlayer& p = listed_[listed_count_++];
        p = {};
        p.peer = o->peer;
        p.entity = o->entity;
        p.life = o->life.life;
        p.deaths = o->life.deaths;
        p.health = o->life.life == Life::Dead ? 0 : o->health;
        p.ghost = o->condition.ghost;
        p.quad_damage = o->condition.quad_damage;
        p.in_menu = o->condition.in_menu;
        p.sits = o->condition.sits;
        p.silent = o->silent;
        p.in_mirror = o->mirrored;
        // Whoever has just died is not there any more, and what a tube lets out is his next body.
        p.shown = o->shown && (o->life.life != Life::Dead || o->shown_life != o->life.number);
        p.here = o->pictured;
        p.comes = o->comes;
        p.eyes = o->picture.eyes;
        p.feet = o->picture.feet;
        p.yaw = o->picture.yaw;
        p.velocity = o->picture.velocity;
    }
}

void Cast::painted_here(rep::PeerId peer, const puppet::Mark& mark, double now) {
    if (peer < others_.size() && others_[peer] && others_[peer]->body.place.figure()) others_[peer]->body.marks.painted_here(mark, now);
}

const RemotePlayer* Cast::find(rep::PeerId peer) const {
    for (const RemotePlayer& p : others())
        if (p.peer == peer) return &p;
    return nullptr;
}

local::ItemIndex Cast::worn(rep::PeerId peer, int slot) const {
    return peer < others_.size() && others_[peer] && slot >= 0 && slot < local::kWornSlots ? others_[peer]->outfit[size_t(slot)] : local::kNothing;
}

InTube Cast::in_tube(rep::PeerId peer, int hand, Vec3& moved) const {
    const Other* o = peer < others_.size() ? others_[peer].get() : nullptr;
    if (!o) return InTube::No;
    if (o->pictured && (o->comes || length_sq(o->moved[hand]) > 0)) {
        moved = o->moved[hand];
        return InTube::Comes;
    }
    return o->life.life == Life::Arriving ? InTube::Unseen : InTube::No;
}

bool Cast::part_pose(rep::PeerId peer, int part, Pose& out) const {
    if (peer >= others_.size() || !others_[peer] || !others_[peer]->shown) return false;
    const Other& o = *others_[peer];
    if (part >= 0 && part < kLinks) out = o.links[size_t(part)];
    else if (pose_of_shape(o.shapes, part, out)) return true;
    else if (part == kLeftWrist || part == kRightWrist) out = o.picture.wrist[part - kLeftWrist];
    else if (part >= kSlots && part <= kSlots + local::kShoulder) out = slot_place(o.links, o.picture.eyes, part - kSlots);
    else return false;
    return true;
}

}  // namespace coop::bodies
