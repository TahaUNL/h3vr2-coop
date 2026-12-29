#include "game/puppet/marks.hpp"

#include <cstdio>

#include "base/mutation.hpp"

namespace coop::puppet {

namespace {

constexpr float kReach = 0.64f;      // points of a mark, along each axis from the middle of the link
constexpr float kLineReach = 0.6f;   // a line further away than that paints nothing on this link
constexpr float kMostRadius = 0.6f, kMostDamage = 15.0f, kMostBleeding = 60.0f;
constexpr float kSamePlace = 0.015f;  // metres

/// Fine steps for small values, coarse ones for large values.
void write_square(Writer& w, float v, float most, int bits) { w.quantized(std::sqrt(clamp01(v / most)), 0, 1, bits); }
float read_square(Reader& r, float most, int bits) {
    const float root = r.quantized(0, 1, bits);
    return root * root * most;
}

void write_point(Writer& w, Vec3 v) {
    for (float c : {v.x, v.y, v.z}) w.quantized(c, -kReach, kReach, 9);
}
Vec3 read_point(Reader& r) {
    Vec3 v;
    for (float* c : {&v.x, &v.y, &v.z}) *c = r.quantized(-kReach, kReach, 9);
    return v;
}

/// The part of the line that is within kLineReach of the origin. False: none.
bool clip(Vec3& a, Vec3& b) {
    const Vec3 way = b - a;
    const float aa = length_sq(way), half = dot(a, way), rest = length_sq(a) - kLineReach * kLineReach;
    if (aa < 1e-10f) return rest <= 0;
    const float root = half * half - aa * rest;
    if (root < 0) return false;
    const float s = std::sqrt(root), from = std::max((-half - s) / aa, 0.0f), to = std::min((-half + s) / aa, 1.0f);
    if (from >= to) return false;
    const Vec3 start = a;
    a = start + way * from;
    b = start + way * to;
    return true;
}

/// As everybody will see it.
Mark as_sent(const Mark& mark) {
    u8 memory[32];
    Writer w{memory};
    write_mark(w, mark);
    Reader r{w.bytes()};
    return read_mark(r);
}

bool same_place(const Mark& a, const Mark& b) {
    if (a.link != b.link || a.line != b.line || distance(a.at, b.at) > kSamePlace) return false;
    // The muzzle strikes him and the shot goes off: a hole of 3 cm in a dent of 10.
    if (is_hole(a) != is_hole(b) && !COOP_MUT("a_hole_is_as_wide_as_the_dent")) return false;
    return !a.line || distance(a.to, b.to) <= kSamePlace;
}

/// Two balls that touch, as one that covers both and has as much paint as they had.
Mark joined(const Mark& a, const Mark& b) {
    const Mark &wide = a.radius >= b.radius ? a : b, &narrow = a.radius >= b.radius ? b : a;
    const float apart = distance(a.at, b.at);
    Mark sum = wide;
    sum.radius = std::min(std::max(wide.radius, (apart + a.radius + b.radius) / 2), kMostRadius);
    if (apart > 0) sum.at = wide.at + (narrow.at - wide.at) * clamp01((sum.radius - wide.radius) / apart);
    const float area = std::max(sum.radius * sum.radius, 1e-6f);
    const float wide_share = wide.radius * wide.radius / area, narrow_share = narrow.radius * narrow.radius / area;
    sum.damage = std::min(wide.damage * wide_share + narrow.damage * narrow_share, kMostDamage);
    sum.deform = std::min(wide.deform * wide_share + narrow.deform * narrow_share, kMostDamage);
    return sum;
}

}  // namespace

Mark wound_of(int link, Vec3 at, float amount) {
    Mark mark;
    mark.link = u8(link);
    mark.at = at;
    mark.radius = 0.01f + 0.39f * clamp01((amount - 1) / 99);
    mark.damage = mark.deform = clamp(amount / 5, 0.0f, 2.0f);
    return mark;
}

Mark stump_of(int link) {
    Mark mark;
    mark.link = u8(link);
    mark.radius = mark.to_radius = 0.28f;
    mark.damage = 15;
    mark.deform = 5;
    return mark;
}

std::string in_words(const Mark& mark) {
    char line[80];
    std::snprintf(line, sizeof line, "link %d, %.3f m, %.2f open, %.2f deep", mark.link, double(mark.radius), double(mark.damage), double(mark.deform));
    return line;
}

/// SosigLink.BluntHit: from 1 mustard on, that is a blow of 5, whose dent is a sixth of the deepest one. And the smallest bits: the game takes larger ones from 200 J on (VfxManager
/// .GetImpactPrefab), a fist brings some 50, and only a sledge that is really swung gets there. What opens him says by its size how strong it was, as in wound_of().
std::optional<float> flying_from(const Mark& mark) {
    if (mark.damage > 0 || COOP_MUT("flesh_flies_at_every_touch")) return clamp01((mark.radius - 0.01f) / 0.39f);
    constexpr float kTouch = 0.16f;  // on the wire a dent comes in steps: 0.14, 0.19
    if (mark.deform > kTouch) return 0.0f;
    return {};
}

void write_mark(Writer& w, const Mark& mark) {
    Vec3 at = mark.at, to = mark.to;
    const bool line = mark.line && clip(at, to);
    w.bits(mark.link, 2);
    w.bit(line);
    write_point(w, at);
    w.quantized(mark.radius, 0, kMostRadius, 6);
    write_square(w, mark.line && !line ? 0.0f : mark.damage, kMostDamage, 6);
    write_square(w, mark.line && !line ? 0.0f : mark.deform, kMostDamage, 6);
    w.bit(mark.bleeding > 0);
    if (mark.bleeding > 0) write_square(w, mark.bleeding, kMostBleeding, 6);
    if (line) {
        write_point(w, to);
        w.quantized(mark.to_radius, 0, kMostRadius, 6);
    }
}

Mark read_mark(Reader& r) {
    Mark mark;
    mark.link = u8(r.bits(2));
    mark.line = r.bit();
    mark.at = read_point(r);
    mark.radius = r.quantized(0, kMostRadius, 6);
    mark.damage = read_square(r, kMostDamage, 6);
    mark.deform = read_square(r, kMostDamage, 6);
    if (r.bit()) mark.bleeding = read_square(r, kMostBleeding, 6);
    if (mark.line) {
        mark.to = read_point(r);
        mark.to_radius = r.quantized(0, kMostRadius, 6);
    }
    return mark;
}

void MarkBatch::add(const Mark& mark) {
    for (Mark& there : marks_)
        if (same_place(there, mark)) {
            there.damage = std::min(there.damage + mark.damage, kMostDamage);
            there.deform = std::min(there.deform + mark.deform, kMostDamage);
            there.bleeding = std::min(there.bleeding + mark.bleeding, kMostBleeding);
            return;
        }
    marks_.push_back(mark);
}

// ---- MarkList

void MarkList::add(const Mark& mark, For whom) {
    if (int(count(whom)) >= (whom == For::Me ? kForMe : most_)) make_room(whom);
    entries_.push_back({++last_, as_sent(mark), whom});
    changed_ |= whom == For::Everybody;
    edition_++;
}

size_t MarkList::count(For whom) const {
    return size_t(std::count_if(entries_.begin(), entries_.end(), [&](const Entry& e) { return e.whom == whom; }));
}

void MarkList::clear() {
    if (entries_.empty() && healed_ == last_) return;
    entries_.clear();
    healed_ = last_;
    changed_ = true;
    edition_++;
}

void MarkList::make_room(For whom) {
    // Only wounds that everybody has painted may become one: whoever has painted number n paints nothing up to n again.
    const auto old = [&](const Entry& e) { return e.whom == whom && (e.number <= written_ || whom == For::Me || COOP_MUT("joins_new_marks")); };
    size_t first = 0, second = 0;
    while (entries_[first].whom != whom) first++;
    float best = 1.0f;  // distance as a share of the two radii: from here on they are two different wounds
    for (size_t i = 0; i < entries_.size(); i++) {
        if (!old(entries_[i])) continue;
        for (size_t k = i + 1; k < entries_.size(); k++) {
            const Mark &a = entries_[i].mark, &b = entries_[k].mark;
            if (!old(entries_[k]) || a.link != b.link || a.line || b.line || (is_hole(a) != is_hole(b) && !COOP_MUT("dents_widen_old_holes"))) continue;
            const float apart = distance(a.at, b.at) / std::max(a.radius + b.radius, 0.01f);
            if (apart < best) best = apart, first = i, second = k;
        }
    }
    if (second > 0) entries_[second].mark = joined(entries_[first].mark, entries_[second].mark);
    entries_.erase(entries_.begin() + std::ptrdiff_t(first));
}

void MarkList::describe(Writer& w, bool mine) const {
    const auto told = [&](const Entry& e) { return e.whom == For::Everybody || mine || COOP_MUT("what_only_i_see_is_told"); };
    w.varint(last_);
    w.varint(last_ - healed_);
    w.varint(u64(std::count_if(entries_.begin(), entries_.end(), told)));
    // From the newest to the oldest. Mostly there is none missing between two of them.
    u32 number = last_ + 1;
    for (size_t i = entries_.size(); i-- > 0;) {
        if (!told(entries_[i])) continue;
        const u32 skipped = std::min(number - entries_[i].number - 1, 0xFFFFu);
        number = entries_[i].number;
        w.bit(skipped > 0);
        if (skipped > 0) w.bits(skipped, 16);
        write_mark(w, entries_[i].mark);
    }
}

void MarkList::write(Writer& w) {
    describe(w);
    written_ = last_;
    changed_ = false;
}

// ---- MarkView

void MarkView::painted_here(const Mark& mark, double now) { own_.push_back({as_sent(mark), now}); }

bool MarkView::take_own(const Mark& mark) {
    if (COOP_MUT("paints_own_again")) return false;
    for (size_t i = 0; i < own_.size(); i++)
        if (same_place(own_[i].mark, mark)) {
            own_.erase(own_.begin() + std::ptrdiff_t(i));
            return true;
        }
    return false;
}

void MarkView::all_again() {
    wipe_ = true;
    own_.clear();
    for (Entry& e : entries_) {
        if (e.to_do != Work::Paint) e.fresh = false;
        e.to_do = Work::Paint;
    }
}

bool MarkView::read(Bytes field) {
    Reader r{field};
    u32 last = 0, healed = 0;
    coming_.clear();
    if (!field.empty()) {
        last = u32(r.varint());
        const u32 since = u32(r.varint());
        healed = last - since;
        const size_t count = r.count(MarkList::kEnemies);
        u32 number = last + 1;
        for (size_t i = 0; i < count && r.ok(); i++) {
            const u32 skipped = r.bit() ? u32(r.bits(16)) : 0;
            number -= skipped + 1;
            coming_.push_back({{number, read_mark(r)}});
            if (since > last || number <= healed || number > last) r.fail();
        }
        if (!r.done()) return false;
        std::reverse(coming_.begin(), coming_.end());
    }

    const bool other_story = known_ && (last < last_ || healed < healed_);
    const bool healed_now = known_ && healed > healed_;
    for (Entry& e : coming_) {
        if (known_ && !other_story && e.wound.number <= last_) {
            // Known. It may still be waiting for its paint.
            for (const Entry& before : entries_)
                if (before.wound.number == e.wound.number) e.to_do = before.to_do, e.fresh = before.fresh;
            continue;
        }
        e.fresh = known_ && !other_story;
        e.to_do = Work::Paint;
    }
    const bool had_paint = !entries_.empty() || !own_.empty();
    entries_.swap(coming_);
    if ((healed_now || other_story) && !COOP_MUT("keeps_healed_marks")) {
        if (had_paint) all_again();
        own_.clear();
    }
    for (Entry& e : entries_)
        if (e.to_do == Work::Paint && take_own(e.wound.mark)) e.to_do = Work::Bleed;
    before_ = other_story ? 0 : last_;
    last_ = last;
    healed_ = healed;
    known_ = true;
    return true;
}

void MarkView::repaint() {
    all_again();
    wipe_ = false;
    for (Entry& e : entries_) e.fresh = COOP_MUT("old_wounds_splash");
}

void MarkView::start_over() {
    repaint();
    wipe_ = true;
}

MarkView::Work MarkView::next(double now) {
    for (const Own& own : own_)
        if (now - own.since > kPatience) {
            all_again();
            break;
        }
    if (wipe_) {
        wipe_ = false;
        return {Work::Wipe};
    }
    for (Entry& e : entries_) {
        if (e.to_do == Work::Nothing) continue;
        const Work work{e.to_do, &e.wound.mark, e.fresh};
        e.to_do = Work::Nothing;
        if (work.what == Work::Bleed && !(work.fresh && work.mark->bleeding > 0)) continue;
        return work;
    }
    return {};
}

}  // namespace coop::puppet
