#include "game/puppet/recorder.hpp"

#include "base/mutation.hpp"

namespace coop::puppet {

namespace {
/// Whatever is further than this from the middle of a link is not on it. The tip of a blade that has just come out is nearer, even after a quick pull.
constexpr float kOnHim = 0.6f;  // metres
bool on_him(Vec3 at) { return length_sq(at) <= kOnHim * kOnHim; }
}  // namespace

std::vector<Hit>& Recorder::List::of(u32 puppet) {
    for (size_t i = 0; i < used; i++)
        if (struck[i].puppet == puppet) return struck[i].hits;
    if (used == struck.size()) struck.emplace_back();
    struck[used].puppet = puppet;
    struck[used].hits.clear();
    return struck[used++].hits;
}

void Recorder::begin(u32 puppet, const Stroke& stroke) {
    puppet_ = puppet;
    stroke_ = stroke;
    if (!COOP_MUT("one_stroke_for_all")) link_ = -1;
}

void Recorder::add(u32 puppet, Hit h) {
    if (puppet == 0 || puppet != puppet_) {
        if (!COOP_MUT("blasts_are_hits")) return;
    }
    if (h.link < 0) h.link = stroke_.link;
    if (h.link >= kLinks) return;
    if (h.link != link_) {
        link_ = h.link;
        number_++;
    }
    h.stroke = number_;
    h.blow = stroke_.blow;
    h.weapon = stroke_.weapon;
    h.blade = stroke_.blade;
    h.into = stroke_.link;
    h.strength = stroke_.strength;
    h.way = finite(stroke_.way) ? stroke_.way : Vec3{};
    if (h.leaf == Leaf::Paint) {
        h.mark.link = u8(h.link);
    } else if (h.leaf != Leaf::PartiallySever && h.blow != Blow::Bullet && !(length_sq(h.direction) > 1e-6f)) {
        // The same for all leaves of the stroke: they have the same place and the same way.
        h.direction = normalized(h.way, normalized(h.normal, {}) * -1.0f);
        if (COOP_MUT("blows_from_nowhere")) h.direction = {};
    }
    // The game takes the place from the blade. When one of the two has been put somewhere else meanwhile (a teleport, a tube), that is metres away from him.
    if (h.blow == Blow::BladeOut && !on_him(h.at) && !COOP_MUT("wounds_in_the_air")) h.at = h.link == stroke_.link && on_him(stroke_.wound) ? stroke_.wound : Vec3{};
    // One number that is none would spoil the message with everything else in it.
    for (float v : {h.amount, h.integrity, h.stagger, h.mustard, h.bleeding, h.trauma, h.impact, h.strength})
        if (!std::isfinite(v)) return;
    if (!finite(h.at) || !finite(h.normal) || !finite(h.direction)) return;
    coming_.of(puppet).push_back(h);
}

void Recorder::publish() {
    end();
    std::swap(coming_, here_);
    coming_.used = 0;
}

std::span<const Hit> Recorder::on(u32 puppet) const {
    for (size_t i = 0; i < here_.used; i++)
        if (here_.struck[i].puppet == puppet) return here_.struck[i].hits;
    return {};
}

}  // namespace coop::puppet
