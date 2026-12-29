#include "game/mirror/twins.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include "base/mutation.hpp"

namespace coop::mirror {

namespace {

constexpr float kGoes = 0.0010f, kComes = 0.0014f;  // radius by distance: about two pixels, as for the pictures of items
constexpr float kMoved = 5e-5f, kTurned = 5e-5f;    // metres; half radians. Less than this comes from the numbers and not from the thing
constexpr float kUnknown = 0.03f;                   // metres: what nobody knows the size of
constexpr float kAnother = 0.05f;                   // metres: a thing that hangs is looked at anew after so much

bool differs(const Pose& a, const Pose& b) {
    const Quat d{a.q.x - b.q.x, a.q.y - b.q.y, a.q.z - b.q.z, a.q.w - b.q.w};
    return distance_sq(a.p, b.p) > kMoved * kMoved || dot(d, d) > kTurned * kTurned;
}
bool differs(Vec3 a, Vec3 b) { return distance_sq(a, b) > 1e-8f * std::max(length_sq(a), 1e-8f); }

float largest(Vec3 v) { return std::max({std::fabs(v.x), std::fabs(v.y), std::fabs(v.z)}); }

}  // namespace

int Twins::twins() const {
    int n = 0;
    for (const Thing& t : things_)
        for (const Part& p : t.parts) n += p.made;
    return n;
}

// ---- what is to be seen

void Twins::begin(const Pose& glass, Vec3 eyes, double now) {
    glass_ = glass;
    eyes_ = relative(glass, {eyes, {}}).p;
    eyes_.z = -eyes_.z;
    now_ = now;
    for (Thing& t : things_) t.seen = false;
}

int Twins::seen(u64 key, const Pose& at, float scale, bool moves, u32 made_of) {
    if (!finite(at) || !(scale > 0)) return -1;
    auto it = std::find_if(things_.begin(), things_.end(), [&](const Thing& t) { return t.key == key; });
    if (it == things_.end()) {
        Thing fresh;
        fresh.key = key;
        fresh.number = scene_.open(key);
        it = things_.insert(things_.end(), std::move(fresh));
    } else if (it->seen) {
        return it->number;  // both of his hands are on it
    }
    it->seen = true;
    it->seen_at = now_;
    it->at = relative(glass_, at);
    it->scale = scale;
    it->moves = moves;
    it->made_of = made_of;
    return it->number;
}

void Twins::end() {
    drop_the_dead();
    for (Thing& t : things_)
        if (!t.seen) leave(t);
    close_some();

    // What has come into his hands is named first.
    int fresh = tune_.searched;
    Thing* due = nullptr;
    double most = 1;
    for (Thing& t : things_) {
        if (!t.seen) continue;
        if (!t.searched) {
            if (fresh-- > 0) search(t);
        } else if (t.made_of != t.searched_of && !COOP_MUT("nobody_sees_what_was_joined")) {
            search(t);
        } else if (const double overdue = (now_ - t.searched_at) / (t.moves ? tune_.again : tune_.later); overdue > most) {
            most = overdue;
            due = &t;
        }
    }
    if (due && !COOP_MUT("nobody_looks_again")) search(*due);

    wanted_.clear();
    for (Thing& t : things_)
        if (t.seen && t.searched) follow(t);

    // The largest first, by the eye.
    const size_t now = std::min(wanted_.size(), size_t(COOP_MUT("all_twins_at_once") ? 1 << 20 : tune_.made));
    std::partial_sort(wanted_.begin(), wanted_.begin() + std::ptrdiff_t(now), wanted_.end(),
                      [](const Wanted& a, const Wanted& b) { return COOP_MUT("the_smallest_come_first") ? a.size < b.size : a.size > b.size; });
    for (size_t i = 0; i < now; i++) {
        Thing& t = things_[wanted_[i].thing];
        Part& p = t.parts[wanted_[i].part];
        const int part = int(wanted_[i].part);
        p.made = scene_.make(t.number, part);
        p.never = !p.made;
        if (!p.made) continue;
        scene_.dress(t.number, part);
        scene_.put(t.number, part, p.beside, p.now.scale);
        scene_.show(t.number, part, true);
        p.put = p.beside, p.scale = p.now.scale, p.mesh = p.now.mesh, p.paint = p.now.paint;
        p.shown = true;
    }
}

/// The game has destroyed it, or the scene has taken its twins.
void Twins::drop_the_dead() {
    for (size_t i = 0; i < things_.size();) {
        if (scene_.alive(things_[i].number)) {
            i++;
            continue;
        }
        const int number = things_[i].number;
        things_.erase(things_.begin() + std::ptrdiff_t(i));
        scene_.close(number);
    }
}

void Twins::leave(Thing& t) {
    if (!t.shown || COOP_MUT("what_is_dropped_stays_in_the_glass")) return;
    t.shown = false;
    scene_.show(t.number, false);
}

void Twins::close_some() {
    int most = COOP_MUT("all_go_at_once") ? 1 << 20 : tune_.closed;
    for (size_t i = 0; i < things_.size() && most > 0;) {
        if (things_[i].seen || now_ - things_[i].seen_at <= tune_.kept || COOP_MUT("twins_never_go")) {
            i++;
            continue;
        }
        const int number = things_[i].number;
        things_.erase(things_.begin() + std::ptrdiff_t(i));
        scene_.close(number);
        most--;
    }
}

bool Twins::put_away(double now) {
    if (things_.empty()) return true;
    now_ = now;
    for (Thing& t : things_) {
        t.seen = false;
        leave(t);
    }
    drop_the_dead();
    close_some();
    return things_.empty();
}

// ---- one thing

void Twins::search(Thing& t) {
    t.searched = true;
    t.searched_at = now_;
    t.searched_of = t.made_of;
    found_.clear();
    if (!scene_.search(t.number, found_)) return;
    before_.swap(t.parts);
    t.parts.clear();
    for (const Scene::Found& f : found_) {
        Part p;
        if (f.was >= 0 && size_t(f.was) < before_.size()) p = before_[size_t(f.was)];
        p.it = f;
        p.never = false;
        t.parts.push_back(p);
    }
    before_.clear();
}

void Twins::look(Thing& t) {
    const Pose object = scene_.pose(t.number);
    for (size_t i = 0; i < t.parts.size(); i++) {
        Part& p = t.parts[i];
        scene_.read(t.number, int(i), p.now);
        if (!p.now.drawn) continue;
        p.beside = relative(object, p.now.at);
        if (!finite(p.beside) || !finite(p.now.scale)) p.now.drawn = false;
    }
}

void Twins::follow(Thing& t) {
    if (!t.placed || differs(t.put, t.at) || t.put_scale != t.scale) {
        scene_.place(t.number, t.at, t.scale);
        t.put = t.at, t.put_scale = t.scale;
        t.placed = true;
    }
    if (!t.shown) scene_.show(t.number, t.shown = true);

    // What hangs somewhere does not change, and of what it is made of nothing moves.
    const bool looks = t.moves || t.searched_at == now_ || COOP_MUT("everything_is_read_in_every_frame");
    if (looks) look(t);
    else if (!t.waits && distance_sq(t.judged.p, t.at.p) < kAnother * kAnother) return;
    t.judged = t.at;
    t.waits = false;
    const size_t number = size_t(&t - things_.data());
    for (size_t i = 0; i < t.parts.size(); i++) {
        Part& p = t.parts[i];
        const Vec3 middle = t.at.point(p.beside.point(scale(p.it.middle, p.now.scale)) * t.scale);
        const float away = distance(eyes_, middle), size = p.it.radius > 0 ? p.it.radius * largest(p.now.scale) * t.scale : kUnknown;
        p.near = size > away * (p.near ? kGoes : kComes) || COOP_MUT("every_screw_is_seen");
        // A barrel that he has pushed through the pane would come out of the mirror.
        const bool before = middle.z > 0 || COOP_MUT("things_come_out_of_the_mirror");
        const bool on = p.now.drawn && p.near && before;
        if (!p.made) {
            if (!on || p.never) continue;
            t.waits = true;
            wanted_.push_back({size / std::max(away, 0.1f), number, i});
            continue;
        }
        if (on != p.shown) scene_.show(t.number, int(i), p.shown = on);
        if (!on) continue;
        if (p.now.mesh != p.mesh || p.now.paint != p.paint) {
            if (!COOP_MUT("twins_keep_their_clothes")) scene_.dress(t.number, int(i));
            p.mesh = p.now.mesh, p.paint = p.now.paint;
        }
        if (differs(p.put, p.beside) || differs(p.scale, p.now.scale)) {
            scene_.put(t.number, int(i), p.beside, p.now.scale);
            p.put = p.beside, p.scale = p.now.scale;
        }
    }
}

}  // namespace coop::mirror
