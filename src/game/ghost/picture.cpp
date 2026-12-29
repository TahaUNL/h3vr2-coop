#include "game/ghost/picture.hpp"

#include <algorithm>
#include <functional>
#include <utility>

#include "base/mutation.hpp"

namespace coop::ghost {

namespace {
constexpr int kMakePerStep = 6;       // objects, before it is shown
constexpr int kMakePerFrame = 8;      // and when it is: a magazine that is pulled out shows all its rounds
constexpr double kSlideTime = 0.05;   // of the rounds in a magazine to their next seats
constexpr size_t kMostCases = 32;
constexpr size_t kMostSlide = 2;      // seats at once; more is not a round that was fed or loaded
constexpr size_t kOpenEnd = 3;        // rounds that are seen from everywhere: they look out of the magazine
constexpr float kAllRounds = 1.5f;    // metres
constexpr float kSomeRounds = 5;      // behind a window every second one, further away every fourth
constexpr float kFurther = 1.25f;     // before it changes back, so that it does not go to and fro
}  // namespace

Picture::Picture(PrefabStore& store, Item item, Canvas& canvas) : store_(store), canvas_(canvas), prefab_(store.get(item)) {}

void Picture::begin() {
    const Template& t = *model();
    make_rest(t, wanted_);
    drawn_.assign(t.parts.size(), {});
    for (size_t i = 0; i < drawn_.size(); i++) drawn_[i].state = rest_of(t.parts[i]);
    todo_parts_.assign(t.parts.size(), false);
    spots_.assign(size_t(kMostRounds), {});
    slides_.resize(t.stacks.size());
    stack_sizes_.assign(t.stacks.size(), 0);
    begun_ = true;
}

void Picture::fill(const GhostState& state) {
    if (!begun_ && model()) begin();
    if (!begun_ || (reader_.complete() && !COOP_MUT("first_picture_wins"))) return;
    wanted_ = state;
    known_ = true;
    streamed_ = false;
    Changes all;
    all.all();
    take_changes(all, -1);
}

void Picture::forget_fields() {
    reader_.clear();
    streamed_ = false;
}

bool Picture::has_work() const { return begun_ ? !built_ && (known_ || reader_.complete()) : prefab_.ready(); }

bool Picture::work(const rep::Playback& now) {
    if (!begun_) {
        if (!prefab_.describe()) return true;
        begin();
        return !has_work();
    }
    if (!has_work()) return true;
    read_fields(now);
    if (rounds_loading_) patience_--;
    int budget = kMakePerStep;
    built_ = (draw(budget) && (!rounds_loading_ || patience_ <= 0)) || COOP_MUT("shown_half_built");
    return built_;
}

void Picture::update(const rep::Playback& now) {
    if (!begun_) return;
    read_fields(now);
    if (!built_) return;
    int budget = kMakePerFrame;
    draw(budget);
}

void Picture::read_fields(const rep::Playback& now) {
    if (!reader_.complete()) {
        streamed_ = false;
    } else {
        Changes changes;
        reader_.show(now, *model(), wanted_, changes);
        take_changes(changes, streamed_ && built_ ? now.time : -1);
        if (!streamed_) watch_.forget();
        watch_.look(now.time, wanted_.rounds, cases_);
        if (!shown_) cases_.clear();
        if (cases_.size() > kMostCases) cases_.erase(cases_.begin(), cases_.end() - i64(kMostCases));
        streamed_ = known_ = true;
    }
    for (size_t s = 0; s < slides_.size(); s++)
        if (!slides_[s].from.empty()) place_stack(s, now.time);
}

/// `time`: of the change; below 0: a new picture, nothing moves to its place.
void Picture::take_changes(const Changes& changes, double time) {
    if (!changes.any()) return;
    if (changes.parts.any())
        for (size_t i = 0; i < todo_parts_.size(); i++)
            if (changes.parts.test(i)) todo_parts_[i] = true;
    if (changes.rounds.any())
        for (size_t i = 0; i < size_t(kMostRounds); i++) {
            if (!changes.rounds.test(i)) continue;
            spots_[i].wanted = wanted_.rounds[i];
            todo_spots_.push_back(i);
        }
    if (!changes.look) return;
    todo_look_ = true;
    for (size_t s = 0; s < stack_sizes_.size(); s++) {
        const size_t before = stack_sizes_[s], now = wanted_.look.stacks[s].shells.size();
        Slide& slide = slides_[s];
        slide.from.clear();
        const size_t shift = before > now ? before - now : now - before;
        if (time >= 0 && shift > 0 && shift <= kMostSlide) {
            // Shell i was the (i + before - now)th until now; a new one comes to its seat by itself.
            slide.start = time;
            for (size_t i = 0; i < now; i++) {
                const size_t was = i + before - now;  // wraps round below 0
                slide.from.push_back(was < before ? spots_[spot_of(s, was)].wanted.pose : wanted_.seats[s].mount * wanted_.seats[s].poses[i]);
            }
        }
        const size_t most = std::max(before, now);
        if (most > 0 && spots_.size() < spot_of(s, most)) spots_.resize(spot_of(s, most));
        for (size_t i = now; i < before; i++) {
            spots_[spot_of(s, i)].wanted = {};
            todo_spots_.push_back(spot_of(s, i));
        }
        stack_sizes_[s] = now;
        place_stack(s, time);
    }
}

void Picture::place_stack(size_t s, double time) {
    const Stack& stack = wanted_.look.stacks[s];
    const Seats& seats = wanted_.seats[s];
    Slide& slide = slides_[s];
    const float way = slide.from.empty() ? 1 : clamp01(float((time - slide.start) / kSlideTime));
    for (size_t i = 0; i < stack.shells.size(); i++) {
        RoundState& wanted = spots_[spot_of(s, i)].wanted;
        const Pose seat = seats.mount * seats.poses[i];
        wanted = {stack.shells[i].type, stack.shells[i].fired, way < 1 ? lerp(slide.from[i], seat, way) : seat};
        if (i == 0 && stack.top_moves) wanted = {};
        todo_spots_.push_back(spot_of(s, i));
    }
    if (way >= 1) slide.from.clear();
}

bool Picture::draw(int& budget) {
    // Everything leaves its list before it is tried: a call of the canvas that throws is not made again in every frame.
    bool all = true;
    for (size_t i = 0; i < todo_parts_.size(); i++) {
        if (!todo_parts_[i]) continue;
        todo_parts_[i] = false;
        if (draw_part(i, budget)) continue;
        todo_parts_[i] = true;
        all = false;
    }
    if (todo_look_ && all) draw_look();

    // From the top of a magazine down.
    todo_spots_.insert(todo_spots_.end(), later_spots_.begin(), later_spots_.end());
    later_spots_.clear();
    std::sort(todo_spots_.begin(), todo_spots_.end(), std::greater<>());
    todo_spots_.erase(std::unique(todo_spots_.begin(), todo_spots_.end()), todo_spots_.end());
    bool loading = false;
    while (!todo_spots_.empty()) {
        const size_t i = todo_spots_.back();
        todo_spots_.pop_back();
        rounds_loading_ = false;
        if (draw_spot(i, budget)) continue;
        later_spots_.push_back(i);
        loading = loading || rounds_loading_;
        all = all && rounds_loading_;
    }
    std::swap(todo_spots_, later_spots_);
    rounds_loading_ = loading;
    return all;
}

bool Picture::draw_part(size_t i, int& budget) {
    const Part& part = model()->parts[i];
    if (!followed(part.kind)) return true;
    const PartState& wanted = wanted_.parts[i];
    DrawnPart& drawn = drawn_[i];
    const int number = int(i);
    if (!wanted.visible && !COOP_MUT("hidden_parts_are_made")) {
        if (drawn.visible) canvas_.show_part(number, false);
        drawn.visible = false;
        return true;
    }
    if (!drawn.made) {
        if (budget <= 0 && !COOP_MUT("everything_in_one_frame")) return false;
        budget--;
        drawn.made = true;  // first: if it cannot be made, it is left out and not tried again in every frame
        canvas_.make(number);
        if (part.kind == PartKind::Text) todo_look_ = true;
        if (part.own_material) {
            todo_look_ = true;
            drawn_look_.sight.reset();
            drawn_look_.decal.reset();
            drawn_look_.flag.clear();
        }
    }
    PartState& state = drawn.state;
    if (wanted.pose != state.pose || wanted.scale != state.scale) canvas_.put_part(number, wanted.pose, wanted.scale);
    if (wanted.mesh != state.mesh && wanted.mesh != kUnknown) canvas_.set_mesh(number, wanted.mesh);
    if (wanted.material != state.material && wanted.material != kUnknown && !part.own_material) canvas_.set_material(number, wanted.material);
    if (wanted.blend != state.blend) canvas_.set_blend(number, wanted.blend);
    state = wanted;
    if (!drawn.visible) canvas_.show_part(number, true);
    drawn.visible = true;
    return true;
}

/// True: done. False: there was no budget for it, or (rounds_loading_) its prefab is not there yet.
bool Picture::draw_spot(size_t i, int& budget) {
    Spot& spot = spots_[i];
    const RoundState& wanted = spot.wanted;
    const int number = int(i);
    const auto hide = [&] {
        if (spot.visible) canvas_.show_round(number, false);
        spot.visible = false;
    };
    if (wanted.type == kNoItem || left_out(i)) {
        hide();
        return true;
    }
    if (spot.type != wanted.type || spot.fired != wanted.fired) {
        const Template* round = round_model(wanted.type);
        if (!round) {
            hide();
            return !rounds_loading_;
        }
        if (budget <= 0) return false;
        budget--;
        spot.type = wanted.type;
        spot.fired = wanted.fired;
        canvas_.make_round(number, *round, wanted.fired);
    }
    if (!spot.visible || spot.pose != wanted.pose) canvas_.put_round(number, wanted.pose);
    spot.pose = wanted.pose;
    if (!spot.visible) canvas_.show_round(number, true);
    spot.visible = true;
    return true;
}

/// Further inside of a magazine than anybody can see from there.
bool Picture::left_out(size_t spot) const {
    if (spot < size_t(kMostRounds) || depth_ == Depth::All || COOP_MUT("all_rounds_from_far_away")) return false;
    const size_t shell = (spot - size_t(kMostRounds)) % kMostShells;
    if (shell < kOpenEnd) return false;
    if (!model()->see_through) return true;
    return shell % (depth_ == Depth::Some ? 2 : 4) != 0;
}

void Picture::look_from(float away) {
    const bool all = away < kAllRounds * (depth_ == Depth::All ? kFurther : 1);
    const bool some = away < kSomeRounds * (depth_ != Depth::Few ? kFurther : 1);
    const Depth depth = all ? Depth::All : some ? Depth::Some : Depth::Few;
    if (depth == depth_) return;
    depth_ = depth;
    for (size_t s = 0; s < stack_sizes_.size(); s++)
        for (size_t i = kOpenEnd; i < stack_sizes_[s]; i++) todo_spots_.push_back(spot_of(s, i));
}

/// Null, and rounds_loading_ says whether to ask again.
const Template* Picture::round_model(Item type) {
    auto at = std::find_if(rounds_.begin(), rounds_.end(), [&](const Round& r) { return r.type == type; });
    if (at == rounds_.end()) at = rounds_.insert(rounds_.end(), {type, store_.get(type)});
    if (at->prefab.ready()) return at->prefab.describe();
    rounds_loading_ = !at->prefab.failed();
    return nullptr;
}

void Picture::draw_look() {
    const LookState& look = wanted_.look;
    todo_look_ = false;
    for (const Label& label : look.labels) {
        if (label.part >= drawn_.size() || !drawn_[label.part].made) continue;
        std::string text = label.text;
        if (reword_) reword_(text);
        auto at = std::find_if(texts_.begin(), texts_.end(), [&](const Label& l) { return l.part == label.part; });
        if (at == texts_.end()) at = texts_.insert(texts_.end(), {label.part, {}});
        else if (at->text == text) continue;
        at->text = std::move(text);
        canvas_.set_text(label.part, at->text);
    }
    const bool sight = look.sight && look.sight != drawn_look_.sight, decal = look.decal && look.decal != drawn_look_.decal;
    const bool flag = !look.flag.empty() && look.flag != drawn_look_.flag;
    const bool activated = look.activated != drawn_look_.activated && (look.activated || !COOP_MUT("blinks_to_the_end"));
    drawn_look_.sight = look.sight;
    drawn_look_.decal = look.decal;
    drawn_look_.flag = look.flag;
    drawn_look_.activated = look.activated;
    if (sight) canvas_.set_sight(*look.sight);
    if (decal) canvas_.set_decal(*look.decal);
    if (flag) canvas_.set_flag(look.flag);
    if (activated) canvas_.set_activated(look.activated);
}

void Picture::place(const Pose& world, float scale) {
    if (!begun_ || !finite(world) || !std::isfinite(scale)) return;
    if (world != pose_ || scale != scale_) canvas_.place(world, scale);
    pose_ = world;
    scale_ = scale;

    const Laser& laser = model()->laser;
    if (laser.line < 0) return;
    const bool on = shown_ && wanted_.look.laser;
    if (!on) {
        if (beam_drawn_) canvas_.set_beam(nullptr);
        beam_drawn_ = false;
        return;
    }
    for (int part : {laser.line, laser.dot})
        if (part >= 0 && !std::exchange(drawn_[size_t(part)].made, true)) canvas_.make(part);
    Pose from = model()->parts[size_t(laser.line)].rest;
    from.p *= scale;
    from = world * from;
    // The numbers of LaserAttachment.
    const float reach = canvas_.reach(from, laser.range);
    Beam beam;
    beam.hits = reach >= 0 && laser.dot >= 0;
    beam.length = reach >= 0 ? reach : laser.range;
    beam.end_width = (beam.length * 0.5f + 1) * laser.width;
    beam.dot = from.p + from.q * Vec3{0, 0, beam.length};
    beam.dot_size = beam.end_width * 1.5f;
    canvas_.set_beam(&beam);
    beam_drawn_ = true;
}

void Picture::show(bool on) {
    on = on && built_;
    if (on != shown_) canvas_.show(on);
    shown_ = on;
}

}  // namespace coop::ghost
