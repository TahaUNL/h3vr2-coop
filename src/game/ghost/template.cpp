#include "game/ghost/template.hpp"

#include <algorithm>
#include <unordered_map>

#include "base/log.hpp"
#include "base/mutation.hpp"
#include "game/ghost/codec.hpp"

namespace coop::ghost {

namespace {

constexpr i16 kOutside = -2;     // not below the item
constexpr int kDeepest = 64;     // more levels than any prefab has: the tree is a circle
constexpr size_t kMostCandidates = 1023;  // what a part can say in its field

class Describer {
public:
    Describer(Tree& tree, Handle root, Template& out) : tree_(tree), root_(root), out_(out) {}

    /// The number of a transform, with everything between it and the root.
    i16 node(Handle at, int depth = 0) {
        if (at == root_) return kRoot;
        if (at == 0 || depth > kDeepest) return kOutside;
        if (auto known = numbers_.find(at); known != numbers_.end()) return known->second;
        const Handle above = tree_.parent(at);
        const i16 parent = node(above, depth + 1);
        if (parent == kOutside) return kOutside;

        Node n;
        n.parent = parent;
        const std::vector<Child>& level = below(above);
        const auto self = std::find_if(level.begin(), level.end(), [&](const Child& c) { return c.handle == at; });
        if (self == level.end()) return kOutside;
        n.name = self->name;
        n.ordinal = u16(std::count_if(level.begin(), self, [&](const Child& c) { return c.name == n.name; }));
        tree_.read(at, n.local, n.scale, n.active);
        const Placed placed = coop::ghost::below(parent == kRoot ? Placed{} : places_[size_t(parent)], n.local, n.scale, n.active);
        out_.nodes.push_back(std::move(n));
        places_.push_back(placed);
        const i16 number = i16(out_.nodes.size() - 1);
        numbers_.emplace(at, number);
        return number;
    }

    bool is_below(i16 node, const std::vector<i16>& any) const {
        for (; node >= 0; node = out_.nodes[size_t(node)].parent)
            if (std::find(any.begin(), any.end(), node) != any.end()) return true;
        return std::find(any.begin(), any.end(), kRoot) != any.end();
    }

    std::vector<i16> nodes(const std::vector<Handle>& list) {
        std::vector<i16> numbers;
        for (Handle h : list) numbers.push_back(node(h));
        return numbers;
    }

    void add(Part part) {
        if (part.node == kOutside) part.node = kRoot, part.kind = PartKind::Never;
        const Placed place = part.node == kRoot ? Placed{} : places_[size_t(part.node)];
        part.rest = place.pose;
        part.rest_scale = place.scale;
        part.visible = part.kind != PartKind::Never && part.enabled && place.active;
        out_.parts.push_back(part);
    }

private:
    struct Child {
        Handle handle;
        std::string name;
    };
    /// The names below a transform are read once: some guns have a hundred parts side by side.
    const std::vector<Child>& below(Handle above) {
        const auto [at, is_new] = levels_.try_emplace(above);
        if (is_new)
            for (int i = 0, count = tree_.children(above); i < count; i++) {
                const Handle h = tree_.child(above, i);
                at->second.push_back({h, tree_.name(h)});
            }
        return at->second;
    }

    Tree& tree_;
    Handle root_;
    Template& out_;
    std::unordered_map<Handle, i16> numbers_;
    std::unordered_map<Handle, std::vector<Child>> levels_;
    std::vector<Placed> places_;  // by node
};

void add_assets(std::vector<Asset>& list, const std::vector<Asset>& more) {
    for (Asset a : more)
        if (list.size() < kMostCandidates && number_of(list, a) == kUnknown) list.push_back(a);
}

}  // namespace

Placed below(const Placed& parent, const Pose& local, Vec3 scale, bool active) {
    return {{parent.pose.p + parent.pose.q * coop::scale(parent.scale, local.p), normalized(parent.pose.q * local.q)},
            coop::scale(parent.scale, scale),
            parent.active && active};
}

std::vector<Piece> pieces_of(const Template& t, const Attach& attach) {
    std::vector<Piece> pieces;
    if (attach.node == kOutside) return pieces;
    for (size_t i = 0; i < t.parts.size(); i++) {
        const Part& part = t.parts[i];
        if (part.kind != PartKind::Mesh && part.kind != PartKind::Skinned) continue;
        // From the part up to the object of the attach, which may be switched off in the prefab.
        std::vector<i16> way;
        i16 node = part.node;
        for (; node >= 0 && node != attach.node; node = t.nodes[size_t(node)].parent) way.push_back(node);
        if (node != attach.node) continue;
        Placed place;
        for (auto n = way.rbegin(); n != way.rend(); ++n) {
            const Node& step = t.nodes[size_t(*n)];
            place = below(place, step.local, step.scale, step.active);
        }
        if (part.enabled && place.active) pieces.push_back({int(i), place.pose, place.scale});
    }
    return pieces;
}

u16 number_of(const std::vector<Asset>& list, Asset asset) {
    const auto at = std::find(list.begin(), list.end(), asset);
    return at == list.end() ? kUnknown : u16(at - list.begin());
}

Template describe(Tree& tree, Handle root, const Findings& found) {
    Template t;
    Describer d(tree, root, t);

    const size_t most = size_t(kMostParts) - std::min(found.muzzles.size(), size_t(kMostParts));
    if (found.renderers.size() > most) COOP_WARN("ghost: a prefab has %d renderers, the last ones are left out", int(found.renderers.size()));
    const std::vector<i16> hidden = d.nodes(found.private_below), swinging = d.nodes(found.dangling_below);

    for (const Findings::Renderer& r : found.renderers) {
        if (r.mesh) add_assets(t.meshes, {r.mesh});
        if (r.material && !r.own_material) add_assets(t.materials, {r.material});
    }
    add_assets(t.meshes, found.meshes);
    add_assets(t.materials, found.materials);

    for (size_t i = 0; i < std::min(found.renderers.size(), most); i++) {
        const Findings::Renderer& r = found.renderers[i];
        Part p;
        p.kind = r.kind;
        p.node = d.node(r.at);
        if (p.kind != PartKind::Text && p.node != kOutside && d.is_below(p.node, hidden)) p.kind = PartKind::Never;
        p.enabled = r.enabled;
        p.own_material = r.own_material;
        p.dangling = p.node != kOutside && d.is_below(p.node, swinging);
        p.mesh = number_of(t.meshes, r.mesh);
        p.material = r.own_material ? kUnknown : number_of(t.materials, r.material);
        p.blend = r.blend;
        d.add(p);
        if (p.kind == PartKind::Line && t.laser.line < 0) t.laser.line = int(i);
        if (p.kind == PartKind::Dot && t.laser.dot < 0) t.laser.dot = int(i);
    }
    for (Handle h : found.muzzles) {
        if (t.parts.size() == size_t(kMostParts)) break;
        Part p;
        p.kind = PartKind::Anchor;
        p.node = d.node(h);
        d.add(p);
        t.muzzles++;
    }
    t.stacks = d.nodes(found.stacks);
    if (t.stacks.size() > kMostStacks) t.stacks.resize(kMostStacks);
    t.movers = d.nodes(found.movers);
    for (auto& [object, link] : found.attaches) t.attaches.push_back({d.node(object), link});
    t.see_through = found.see_through;
    t.laser.range = found.laser_range;
    t.laser.width = found.laser_width;
    return t;
}

std::vector<Handle> find_nodes(const Template& t, Tree& tree, Handle root, std::span<const Handle> movers) {
    struct Child {
        std::string name;
        Handle handle;
    };
    std::unordered_map<Handle, std::vector<Child>> levels;  // the names below a transform are read once
    std::vector<Handle> found(t.nodes.size(), 0);
    std::vector<bool> named(t.nodes.size(), false);  // by a component, which knows better than any name
    if (!COOP_MUT("bind_ignores_movers"))
        for (size_t i = 0; i < std::min(movers.size(), t.movers.size()); i++) {
            if (t.movers[i] < 0) continue;
            found[size_t(t.movers[i])] = movers[i];
            named[size_t(t.movers[i])] = true;
        }

    for (size_t i = 0; i < t.nodes.size(); i++) {
        if (named[i]) continue;
        const Node& n = t.nodes[i];
        const Handle above = n.parent == kRoot ? root : found[size_t(n.parent)];
        if (!above) continue;
        // Count only those with the same name that no component names: the others may have left, or have come back to
        // the end of the list.
        int ordinal = COOP_MUT("bind_ignores_ordinal") ? 0 : n.ordinal;
        for (size_t k = 0; k < t.nodes.size() && ordinal > 0; k++) {
            const Node& other = t.nodes[k];
            ordinal -= named[k] && other.parent == n.parent && other.ordinal < n.ordinal && other.name == n.name;
        }
        auto [level, is_new] = levels.try_emplace(above);
        if (is_new)
            for (int c = 0, count = tree.children(above); c < count; c++) {
                const Handle h = tree.child(above, c);
                if (std::find(movers.begin(), movers.end(), h) == movers.end()) level->second.push_back({tree.name(h), h});
            }
        for (const Child& c : level->second)
            if (c.name == n.name && ordinal-- == 0) {
                found[i] = c.handle;
                break;
            }
    }
    return found;
}

}  // namespace coop::ghost
