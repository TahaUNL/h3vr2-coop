#include "game/bodies/me.hpp"

#include <algorithm>
#include <utility>

#include "base/hash.hpp"
#include "base/log.hpp"
#include "base/mutation.hpp"
#include "game/schema.hpp"

namespace coop::bodies {

using puppet::kLinks;
using puppet::Links;

namespace {

constexpr rep::FieldId kIds[] = {game::player_state::kLife, game::player_state::kHealth, game::player_state::kOutfit, game::player_state::kMarks,
                                 game::player_state::kPowers, game::player_state::kTall};
/// So long a field waits after it was written, unless my life changes: then everything goes at once.
constexpr double kPauses[] = {0, 0.1, 0.1, 0.15, 0, 0};
constexpr double kKilledBy = 0.5;      // seconds: what has hurt him longer ago has not killed him
constexpr double kRisen = 3;           // seconds on his feet, although he is dead for everybody
constexpr double kPatience = 8;        // seconds until a body that cannot be built is given up
constexpr float kTooHigh = 0.15f, kTooHighFor = 10;  // metres, seconds

constexpr const char* kMyImages = "my figures in the mirror and in the menu";

float how_tall(const local::Player& me) { return puppet::how_tall(me.sits, me.calibrated, me.nodded); }

}  // namespace

// ---- what happens to me

void Me::set_life(Life life, int deaths) {
    life_.set(life);
    life_.count(deaths);
}

void Me::lie_down(int deaths) {
    life_.lie_down();
    life_.count(deaths);
}

void Me::hurt(const Hurt& hurt, double now) {
    if (there_ && (hurt.amount > 0 || !COOP_MUT("the_dead_lose_nothing_more"))) {
        auto lost = strain_of(hurt, drawn_);
        if (!hurt.pieces.empty() && hurt.pieces[0].thrown > 0 && !COOP_MUT("a_grenade_counts_twice")) {
            if (const Vec3 from = hurt.pieces[0].from; !(from == grenade_.at) || now != grenade_.when) grenade_ = {from, now, {}};
            for (size_t i = 0; i < lost.size(); i++) {
                const float before = std::exchange(grenade_.lost[i], std::max(grenade_.lost[i], lost[i]));
                lost[i] = grenade_.lost[i] - before;
            }
        }
        for (int i = 0; i < kLinks; i++) life_.strain(i, lost[size_t(i)], 0);
    }
    if (!(hurt.amount > 0)) return;
    hurt_at_ = now;
    if (!there_) return;
    life_.pushed(push_of(hurt, link_pushed(hurt, drawn_)));
    if (Wounds* known = Wounds::current()) return add_wounds(known->take());
    const std::vector<puppet::Mark> wounds = wounds_of(hurt, drawn_);
    constexpr const char* kBy[] = {"a bullet", "a blow, by the game's rule", "a blast", "nothing"};
    add_wounds(wounds, kBy[int(hurt.by)]);
    if (!wounds.empty()) return;
    const auto mark = only_for_me(hurt, drawn_);
    if (!mark) return;
    marks_.add(*mark, puppet::MarkList::For::Me);
    COOP_INFO("bodies: only my own figures get a hole, by %s: %s", hurt.by == Hurt::By::Other ? "a fall or a laser" : "what has hit my hand", puppet::in_words(*mark).c_str());
}

/// Holes where somebody was struck with a fist were seen in an evening, and nobody could say where they came from: now the log can.
void Me::add_wounds(std::span<const puppet::Mark> marks, const char* by) {
    for (const puppet::Mark& mark : marks) {
        marks_.add(mark);
        if (puppet::is_hole(mark)) COOP_INFO("bodies: I have a hole by %s: %s", by, puppet::in_words(mark).c_str());
    }
}

// ---- around me

void Me::session(rep::Replicator* registry) {
    take_images(false);
    registry_ = registry;
    entity_ = rep::kNoEntity;
    too_high_for_ = 0;
    if (!COOP_MUT("told_once_for_ever")) told_my_height_ = false;
    if (!registry) fallen_.reset();
}

void Me::scene_leaving() {
    own_.place.drop();
    fallen_.reset();
    images_.clear();
    there_ = false;
}

bool Me::part_pose(int part, Pose& out) const {
    if (!there_) return false;
    if (part >= 0 && part < kLinks) out = drawn_[size_t(part)];
    else if (part == kLeftWrist || part == kRightWrist) out = wrists_[part - kLeftWrist];
    else if (part >= kSlots && part <= kSlots + local::kShoulder) out = slot_place(links_, stance_.eyes, part - kSlots);
    else return false;
    return true;
}

Links Me::seen() const { return there_ ? puppet::under_his_eyes(drawn_, stance_) : drawn_; }

bool Me::seen_pose(int part, Pose& out, const local::Player& read, float dt) const {
    if (!there_ || part < 0 || part >= kLinks || COOP_MUT("blades_stick_beside_me")) return part_pose(part, out);
    // With the pose of the last frame it would slide in its wound whenever I start or stop.
    if (read.there && finite(read.eyes) && finite(read.feet) && !COOP_MUT("blades_lag_behind_me")) {
        puppet::Stance stance{read.eyes, read.feet.y, read.yaw, stance_.tall};
        if (stance != stance_) {
            puppet::Growing growing = growing_;
            stance.tall = growing.follow(how_tall(read), dt, false);
            Links next = puppet::body_links(stance);
            puppet::Swing swing = swing_;
            swing.apply(next, dt);
            out = puppet::under_his_eyes(next, stance)[size_t(part)];
            return true;
        }
    }
    out = seen()[size_t(part)];
    return true;
}

// ---- every frame

void Me::late(double now, float dt, const local::Player& me) {
    now_ = now;
    const bool same = there_ && me.there && me.rig == rig_;
    // Which one it is he is told in the next frame.
    if (same && alive_ && !me.alive && life_.set(Life::Dead)) life_.count(0);
    life_.settle(now - hurt_at_ < kKilledBy);
    // Whoever is put back by the game is made well, except out of a pit: that is no death, but it leaves him one of his hundred, and in the same moment he is
    // in his tube. He cries where he was in the last frame.
    const float health = me.most_health > 0 ? me.health / me.most_health : 0;
    const bool fell = same && resetting_ && !me.resetting && health < 0.999f && !COOP_MUT("falls_in_silence");
    resetting_ = me.there && me.resetting;
    if (life() == Life::Dead && last_life_ != Life::Dead && there_ && entity_ != rep::kNoEntity && !(life_.laid_down() && !COOP_MUT("his_own_corpse_in_the_start_room"))) cry(true), leave_body(me);
    else if (fell && entity_ != rep::kNoEntity) cry(true);
    // Nobody has said that he is back, but the game has him on his feet: without this he stayed a corpse for all others.
    if (life() != Life::Dead || !me.alive || !me.there) lay_at_ = now;
    else if (now - lay_at_ > kRisen && !COOP_MUT("stays_dead_for_the_others")) life_.set(Life::Alive);
    last_life_ = life();

    const Links before = links_;
    const bool was_there = there_;
    const u8 jumps = sampler_.jumps();
    there_ = me.there && finite(me.eyes) && finite(me.feet);
    rig_ = me.rig;
    alive_ = me.there && me.alive;
    sampler_.watch(me, dt);
    if (there_) {
        stance_ = {me.eyes, me.feet.y, me.yaw, growing_.follow(how_tall(me), dt, !was_there)};
        links_ = puppet::body_links(stance_);
        for (int h = 0; h < local::kHands; h++) wrists_[h] = me.hand[h].wrist;
        if (same && distance(before[puppet::kHead].p, links_[puppet::kHead].p) < 0.5f) measure(motions_, before, links_, dt);
        else motions_ = {};
    }

    // A new life has no wounds, and neither has who is healed completely.
    const bool healed = same && health >= 0.999f && health_ < 0.999f;
    if (lived_ != life_.state().number) {
        lived_ = life_.state().number;
        sampler_.jumped();
        if (!COOP_MUT("pain_outlives_him")) cries_.stop();
        if (!COOP_MUT("wounds_outlive_him")) heal();
    } else if (healed) {
        heal();
    }
    // Else whoever was shot at the whole evening, and healed each time, would fall apart when he trips.
    if (same && health > health_) life_.mend(healed ? 1 : health - health_);
    const float lost = 100 * (health_ - health);
    health_ = health;

    drawn_ = links_;
    if (there_ && !COOP_MUT("i_do_not_sway")) swing_.apply(drawn_, dt, !was_there || jumps != sampler_.jumps());
    // Whatever has met him in this frame counts together, and what has cost him nothing is no reason. Of what kills him only his death is heard.
    const bool lives = (me.alive && life() == Life::Alive) || COOP_MUT("two_cries_for_one_death");
    if (same && lost > 0 && lives && entity_ != rep::kNoEntity && cries_.hurt(lost, now)) cry(false);

    write(now, me);
    tell_him_his_height(dt, me);
    if (!attempt(stage_, "own body", [&] { show_own(now, dt, me); })) own_.place.failed(now);
    if (!attempt(stage_, "own corpse", [&] { show_fallen(now, me); })) fallen_.reset();
    take_images(with_others());
    if (images_are_ours_ && there_) attempt(stage_, kMyImages, [&] { show_images(now); });
}

void Me::cry(bool dies) {
    attempt(stage_, "a cry", [&] { stage_.cry(entity_, drawn_[puppet::kHead].p, dies); });
}

void Me::heal() { marks_.clear(); }

void Me::leave_body(const local::Player& me) {
    fallen_ = std::make_unique<Fallen>(stage_, now_);
    fallen_->links = drawn_;
    fallen_->tall = stance_.tall;
    fallen_->motions = motions_;
    fallen_->death = life_.state();
    fallen_->outfit = me.all_worn();
    fallen_->seed = mix64(u64(entity_) << 8 | life_.state().number);
    buffer_.clear();
    Writer w{buffer_};
    marks_.describe(w);
    fallen_->marks.read(buffer_);
}

void Me::encode(const local::Player& me) {
    const auto to = [&](int field, auto&& writes) {
        fields_[field].bytes.clear();
        Writer w{fields_[field].bytes};
        writes(w);
    };
    to(kLife, [&](Writer& w) { bodies::write(w, life_.state()); });
    to(kHealth, [&](Writer& w) { write_health(w, me.alive && me.most_health > 0 ? me.health / me.most_health : 0); });
    to(kOutfit, [&](Writer& w) { bodies::write(w, me.worn); });
    to(kPowers, [&](Writer& w) { bodies::write(w, Condition{me.ghost, me.quad_damage, me.in_menu, me.sits}); });
    to(kTall, [&](Writer& w) { write_tall(w, how_tall(me)); });
}

/// The game takes his height at every start, and many sit on a sofa then. When they stand up their feet hang in the air, and only the others
/// see it.
void Me::tell_him_his_height(float dt, const local::Player& me) {
    if (!registry_ || told_my_height_) return;
    // Who is taller than a body can be has done nothing wrong.
    const float tall = how_tall(me), set = tall < puppet::kTallest ? tall : me.calibrated, eyes = me.eyes.p.y + puppet::nodded(me.eyes.q) - me.feet.y;
    if (!there_ || !me.alive || me.sits || (!(eyes > set + kTooHigh) && !COOP_MUT("a_moment_counts"))) too_high_for_ = 0;
    else if (me.on_his_feet || COOP_MUT("told_on_a_ladder")) too_high_for_ += dt;
    if (too_high_for_ < kTooHighFor) return;
    told_my_height_ = true;
    attempt(stage_, "a word about my height", [&] { stage_.say("Your body is too short", "\"Calibrate Height\" on a Vend-O: settings, locomotion."); });
}

void Me::write(double now, const local::Player& me) {
    if (!registry_ || !registry_->in_world() || !there_) return;
    if (entity_ != rep::kNoEntity && !registry_->find(entity_)) {
        // The host did not want it, or has ended it. Not at once again: he would have to say no in every frame.
        entity_ = rep::kNoEntity;
        again_at_ = now + 1;
    }
    // Of an earlier time: this feature was switched off and on again. Nobody can have two.
    if (entity_ == rep::kNoEntity && !COOP_MUT("comes_twice"))
        registry_->each(game::kPlayer, [&](rep::Entity& e) { if (e.owner == registry_->self()) entity_ = e.id, enters_ = true; });
    const bool spawns = entity_ == rep::kNoEntity, enters = spawns || enters_;
    if (spawns && now < again_at_) return;
    encode(me);

    // What belongs together goes together: with a new life its clean skin, with a death the last wounds.
    const bool all = enters || fields_[kLife].changed();
    const auto due = [&](int i) { return all || now - fields_[i].at >= kPauses[i]; };
    const bool wounds = (marks_.changed() || enters) && (due(kMarks) && !(all && COOP_MUT("death_is_told_alone")));
    if (wounds) {
        fields_[kMarks].bytes.clear();
        Writer w{fields_[kMarks].bytes};
        marks_.write(w);
    }
    rep::FieldValue values[kFields];
    size_t count = 0;
    bool goes[kFields] = {};
    for (int i = 0; i < kFields; i++) {
        goes[i] = i == kMarks ? wounds : enters || (fields_[i].changed() && due(i));
        if (goes[i]) values[count++] = {kIds[i], fields_[i].bytes};
    }

    bool written = count == 0;
    if (spawns) {
        entity_ = registry_->spawn(game::kPlayer, {}, {values, count});
        written = entity_ != rep::kNoEntity;
        again_at_ = now + 1;
    } else if (count > 0) {
        written = registry_->set_state(entity_, {values, count});
    }
    if (!written) return;
    enters_ = false;
    for (int i = 0; i < kFields; i++)
        if (goes[i]) fields_[i].sent = fields_[i].bytes, fields_[i].at = now;
    if (enters || registry_->network_tick()) write_streams(now, me);
}

void Me::write_streams(double, const local::Player& me) {
    const Life life = life_.state().life;
    if (life == Life::Waiting || life == Life::Dead) return;  // nobody shows it
    Sampler::Grip grips[local::kHands];
    for (int h = 0; h < local::kHands; h++) {
        const Stage::Held held = stage_.in_hand(h);
        const rep::Entity* item = held.item != rep::kNoEntity ? registry_->find(held.item) : nullptr;
        const bool certain = item && item->owner == registry_->self() && item->confirmed && !item->claiming;
        if (certain || (item && COOP_MUT("grips_what_is_not_mine_yet"))) grips[h] = {held.item, relative(held.at, me.hand[h].wrist)};
    }
    const double time = registry_->host_time();
    const Sampler::Sample& s = sampler_.take(me, grips, life_.state().number, time);
    const auto send = [&](rep::FieldId field, const auto& value) {
        buffer_.clear();
        Writer w{buffer_};
        bodies::write(w, value);
        if (w.ok()) registry_->set_stream(entity_, field, buffer_, time);
    };
    send(game::player_stream::kBody, s.body);
    for (int h = 0; h < local::kHands; h++) {
        send(rep::FieldId(game::player_stream::kLeftHand + h), s.hand[h]);
        if (s.fingers_changed[h]) send(rep::FieldId(game::player_stream::kLeftFingers + h), s.fingers[h]);
    }
}

void Me::tell(puppet::MarkView& view, u32& edition, bool mine) {
    if (edition == marks_.edition()) return;
    edition = marks_.edition();
    buffer_.clear();
    Writer w{buffer_};
    marks_.describe(w, mine);
    view.read(buffer_);
}

/// A guest is never alone. A host is as long as nobody has come to him, or when all have gone: then he plays the stock game.
bool Me::with_others() const {
    if (!registry_) return false;
    if (registry_->self() != rep::kHost || COOP_MUT("an_open_door_is_company")) return true;
    for (rep::PeerId p = 0; p < rep::kMaxPeers; p++)
        if (p != rep::kHost && registry_->phase(p) != rep::PeerPhase::Absent) return true;
    return false;
}

void Me::take_images(bool ours) {
    if (ours == images_are_ours_) return;
    // The game goes on with its figures: whatever has not been looked at yet is painted now.
    if (!ours && there_ && !COOP_MUT("what_nobody_has_looked_at_is_lost")) attempt(stage_, kMyImages, [&] { show_images(now_, true); });
    images_.clear();
    images_are_ours_ = ours;
}

/// The game's own figures of me show what all other pictures of me show, and nobody pays for it but whoever looks at them. By its own rule the game would open the flesh for
/// everything that costs me something, and know nothing of what costs me nothing. `last`: they are the game's again, and have what it would have painted, looked at or not.
void Me::show_images(double now, bool last) {
    if (COOP_MUT("my_figures_get_nothing_from_us")) return;
    const std::span<Likeness* const> figures = stage_.my_images();
    images_.resize(figures.size());
    for (size_t i = 0; i < figures.size(); i++) {
        Image& image = images_[i];
        if ((image.done && image.wounds == marks_.edition()) || !(last ? figures[i]->begun() : figures[i]->seen())) continue;
        tell(image.marks, image.wounds, true);
        const Figure::As as = figures[i]->mirrored() && !COOP_MUT("the_glass_turns_nothing_round") ? Figure::As::Image : Figure::As::Other;
        image.done = Cast::paint(*figures[i], image.marks, image.bleeding, now, last, as);
    }
}

void Me::show_own(double now, float dt, const local::Player& me) {
    // What hurts me is on it in the same frame, as it will be on the picture that the others have of me.
    if (!COOP_MUT("my_wounds_are_for_the_others")) tell(own_.marks, own_wounds_, false);
    const bool stands = there_ && me.alive && !me.resetting && life() == Life::Alive && !(COOP_MUT("no_body_when_i_crouch") && me.eyes.p.y - me.feet.y < 0.55f);
    if (own_.place.update({own_wanted_ && there_, Figure::As::Own, registry_ ? registry_->self() : rep::kNoPeer, rep::kNoEntity,
                           seen_on(Figure::As::Own, COOP_MUT("he_does_not_see_what_only_he_has") ? me.worn : me.all_worn()), 1}, now)) {
        own_.marks.repaint();
        own_.bleeding.stop();
    }
    Figure* figure = own_.place.figure();
    if (!figure) return;
    own_.bleeding.advance(dt);
    // As the others see me, head and all, but below my eyes. These are inside the head, and skin is not drawn from inside.
    if (stands) figure->pose(seen(), wrists_, {me.hand[0].fingers, me.hand[1].fingers}, true);
    Cast::paint(own_, now, true, Figure::As::Own);
    figure->show(stands);
}

void Me::show_fallen(double now, const local::Player& me) {
    if (!fallen_) return;
    Fallen& f = *fallen_;
    if (now - f.since > kPatience || !there_) return fallen_.reset();
    if (!f.place.update({true, Figure::As::Fallen, registry_ ? registry_->self() : rep::kNoPeer, rep::kNoEntity,
                         seen_on(Figure::As::Fallen, f.outfit), 4}, now))
        return;
    std::unique_ptr<Figure> figure = f.place.take();
    figure->pose(puppet::joined(f.links, f.tall), wrists_, {me.hand[0].fingers, me.hand[1].fingers}, true);
    for (;;) {
        const puppet::MarkView::Work work = f.marks.next(now);
        if (work.what == puppet::MarkView::Work::Nothing) break;
        if (work.what == puppet::MarkView::Work::Paint) figure->paint(*work.mark, false);
    }
    figure->show(true);
    cast_.add_corpse(Corpse(std::move(figure), f.death, f.motions, f.tall, now, f.seed), now);
    fallen_.reset();
}

}  // namespace coop::bodies
