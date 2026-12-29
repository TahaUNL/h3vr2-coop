#include "game/ghost/capture.hpp"

#include <algorithm>
#include <utility>

#include "base/mutation.hpp"
#include "game/ghost/codec.hpp"

namespace coop::ghost {

namespace {
constexpr float kReach = 3;         // metres; what is further away from its place in the item is not shown with it
constexpr size_t kNextRounds = 2;

template <class... V>
bool finite(const V&... v) {
    return (... && (std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z) && std::isfinite(v.w)));
}

/// Relative to the item. Two things below one parent are compared there: world coordinates far from the origin are
/// rough, and a part that lies still would seem to tremble.
Pose seen_from(const Whereabouts& item, const Whereabouts& part) {
    return item.parent == part.parent && !COOP_MUT("always_through_the_world") ? relative(item.local, part.local) : relative(item.world, part.world);
}
}  // namespace

size_t drawn_rounds(const Template& t, bool enclosed, size_t shown_by_game) {
    return enclosed && !t.see_through && !COOP_MUT("closed_magazines_are_full") ? std::min(shown_by_game, kNextRounds) : shown_by_game;
}

Capture::Capture(const Template& t) : template_(t), wanted_(t.nodes.size(), false), nodes_(t.nodes.size()) {
    const auto want = [&](i16 node) {
        for (; node >= 0; node = t.nodes[size_t(node)].parent) wanted_[size_t(node)] = true;
    };
    for (const Part& p : t.parts)
        if (followed(p.kind)) want(p.node);
    for (i16 node : t.stacks) want(node);
    make_rest(t, state_);
    contents_.resize(t.stacks.size());
}

void Capture::throws_out(int place, const RoundState& round) {
    if (place < 0 || place >= kMostRounds || round.type == kNoItem || !finite(round.pose) || COOP_MUT("cases_leave_unseen")) return;
    Thrown& t = thrown_[size_t(place)];
    t = {thrown_more(t.count, 1), round.type, round.pose};
}

const GhostState& Capture::read(LiveItem& item) {
    read_nodes(item);
    for (size_t i = 0; i < template_.parts.size(); i++)
        if (followed(template_.parts[i].kind)) read_part(item, i);

    before_ = state_.rounds;
    state_.rounds.fill({});
    item.rounds(state_.rounds);
    for (size_t i = 0; i < state_.rounds.size(); i++) {
        RoundState& r = state_.rounds[i];
        if (r.type == kNoItem) r = {};
        else if (!finite(r.pose)) not_finite++, r = before_[i];
        else if (length_sq(r.pose.p) > kReach * kReach) r = {};
        r.thrown = thrown_[i];
    }

    look_.laser = look_.activated = false;
    look_.sight.reset();
    look_.decal.reset();
    look_.flag.clear();
    item.look(look_);
    state_.look.laser = look_.laser;
    state_.look.activated = look_.activated;
    if (!look_.sight || finite(look_.sight->place, look_.sight->edge)) state_.look.sight = look_.sight;
    else not_finite++;
    if (!look_.decal || finite(look_.decal->place)) state_.look.decal = look_.decal;
    else not_finite++;
    if (state_.look.flag != look_.flag) state_.look.flag = look_.flag;

    size_t labels = 0;
    for (size_t i = 0; i < template_.parts.size(); i++) {
        if (template_.parts[i].kind != PartKind::Text || !state_.parts[i].visible || labels == kMostLabels) continue;
        if (labels == state_.look.labels.size()) state_.look.labels.emplace_back();
        Label& label = state_.look.labels[labels++];
        const std::string_view text = item.text(int(i));
        label.part = u8(i);
        if (label.text != text) label.text = text;
    }
    state_.look.labels.resize(labels);

    read_stacks(item);
    return state_;
}

void Capture::read_nodes(LiveItem& item) {
    bool knows_item = false;
    Whereabouts here;
    for (size_t i = 0; i < nodes_.size(); i++) {
        if (!wanted_[i]) continue;
        const Node& n = template_.nodes[i];
        Found& found = nodes_[i];
        NodeNow now;
        item.node(int(i), now);
        found.alive = now.alive;
        if (!now.alive) continue;
        const Found above = n.parent == kRoot ? Found{true, {}} : nodes_[size_t(n.parent)];
        // What hangs on something dead is dead too; if it lives it has left before.
        if ((now.attached && above.alive) || COOP_MUT("loose_parts_stay")) {
            found.place = below(above.place, now.local, now.scale, now.active);
        } else {
            // It has left the item but is still a part of how it looks: the barrel of a gun that breaks open, a pin
            // that has just been pulled.
            if (!knows_item) here = item.whereabouts(kRoot), knows_item = true;
            found.place = {seen_from(here, item.whereabouts(int(i))), now.scale, now.active};
        }
    }
}

void Capture::read_part(LiveItem& item, size_t i) {
    const Part& part = template_.parts[i];
    PartState& state = state_.parts[i];
    const Found found = part.node == kRoot ? Found{true, {}} : nodes_[size_t(part.node)];
    const auto hide = [&] { state = rest_of(part), state.visible = false; };
    if (!found.alive || !found.place.active) return hide();
    if (!finite(found.place.pose) || !finite(found.place.scale)) {
        not_finite++;
        return;
    }
    if (distance_sq(found.place.pose.p, part.rest.p) > kReach * kReach) return hide();

    if (part.kind != PartKind::Anchor) {
        RendererNow now;
        item.renderer(int(i), now);
        if (!now.enabled) return hide();
        const auto recognize = [&](u16& number, const std::vector<Asset>& list, Asset asset) {
            const u16 known = number_of(list, asset);
            if (known == kUnknown) unknown_looks++;
            else number = known;
        };
        if (part.mesh != kUnknown) recognize(state.mesh, template_.meshes, now.mesh);
        if (part.material != kUnknown) recognize(state.material, template_.materials, now.material);
        if (part.kind == PartKind::Skinned && std::isfinite(now.blend)) state.blend = clamp(now.blend, 0, 100);
    }
    state.visible = true;
    state.pose = found.place.pose;
    state.scale = found.place.scale;
}

void Capture::read_stacks(LiveItem& item) {
    for (size_t s = 0; s < template_.stacks.size(); s++) {
        stack_.shells.clear();
        stack_.enclosed = stack_.top_moves = false;
        item.stack(int(s), stack_);

        Stack& stack = state_.look.stacks[s];
        Seats& seats = state_.seats[s];
        const i16 node = template_.stacks[s];
        const Found place = node == kRoot ? Found{true, {}} : node < 0 ? Found{} : nodes_[size_t(node)];
        if (place.alive && finite(place.place.pose)) seats.mount = place.place.pose;
        if (!place.alive || length_sq(seats.mount.p) > kReach * kReach) stack_.shells.clear();

        // Where a round sits depends on nothing but what is in the magazine: on all of it, also on what is not drawn.
        const size_t drawn = std::min(drawn_rounds(template_, stack_.enclosed, stack_.shells.size()), kMostShells);
        if ((stack_.shells != contents_[s] && !COOP_MUT("seats_of_what_is_drawn")) || drawn != stack.shells.size()) {
            contents_[s] = stack_.shells;
            seats.poses.clear();
            if (drawn > 0) item.seats(int(s), drawn, seats.poses);
            const auto bad = std::find_if(seats.poses.begin(), seats.poses.end(), [](const Pose& p) { return !finite(p); });
            if (bad != seats.poses.end()) not_finite++, seats.poses.erase(bad, seats.poses.end());
            seats.poses.resize(std::min(seats.poses.size(), drawn));
            stack.shells.assign(stack_.shells.begin(), stack_.shells.begin() + i64(seats.poses.size()));
        }
        stack.top_moves = stack_.top_moves && !stack.shells.empty();

        // The one on its way is a round that moves. These places are the last ones of the list.
        const size_t place_of_top = state_.rounds.size() - 1 - s;
        if (stack.top_moves && s < state_.rounds.size()) {
            if (finite(stack_.top)) state_.rounds[place_of_top] = {stack.shells[0].type, stack.shells[0].fired, stack_.top};
            else not_finite++, stack.top_moves = false;
        }
    }
}

}  // namespace coop::ghost
