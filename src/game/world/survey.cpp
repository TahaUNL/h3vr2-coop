#include "game/world/survey.hpp"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <unordered_map>

#include "base/bytes.hpp"
#include "base/hash.hpp"
#include "base/mutation.hpp"

namespace coop::world {

namespace {

constexpr u8 kFormat = 2;
constexpr size_t kMostRoots = 4000, kMostThings = 8000;

// Metres. A root is found again within kSameRoot of where the host has it; a thing whose name does not help
// within kSamePlace of where his is.
constexpr float kSameRoot = 1.0f, kSamePlace = 0.3f;
constexpr float kGrid = 0.25f;  // for the names of loose roots
constexpr size_t kMostReportLines = 200;
constexpr int kFewPlaces = 2;  // rooms and halls that may differ in any level; in a large one a tenth

std::string text(const char* format, ...) {
    char buffer[256];
    va_list args;
    va_start(args, format);
    std::vsnprintf(buffer, sizeof buffer, format, args);
    va_end(args);
    return buffer;
}

u64 root_name(const Root& r) {
    Digest d;
    d.add(u64(r.kind)).add(r.room).add(r.entrance).add(r.name);
    if (r.kind == Root::Kind::Loose)
        for (float v : {r.at.x, r.at.y, r.at.z}) d.add(u64(i64(std::floor(v / kGrid + 0.5f))));
    return d.value();
}

/// Pairs of close things, the closest first. `distance(a, b)`: negative if they cannot be the same.
template <class D, class F>
void pair_nearest(const std::vector<int>& a, const std::vector<int>& b, float reach, D&& distance, F&& matched) {
    struct Pair {
        float distance;
        int a, b;
    };
    std::vector<Pair> pairs;
    for (int i : a)
        for (int k : b)
            if (float d = distance(i, k); d >= 0 && d <= reach) pairs.push_back({d, i, k});
    std::sort(pairs.begin(), pairs.end(), [](const Pair& x, const Pair& y) {
        return x.distance != y.distance ? x.distance < y.distance : x.a != y.a ? x.a < y.a : x.b < y.b;
    });
    std::vector<int> done_a, done_b;
    for (const Pair& p : pairs) {
        if (std::find(done_a.begin(), done_a.end(), p.a) != done_a.end()) continue;
        if (std::find(done_b.begin(), done_b.end(), p.b) != done_b.end()) continue;
        done_a.push_back(p.a);
        done_b.push_back(p.b);
        matched(p.a, p.b);
    }
}

bool is_place(const Root& r) { return r.kind == Root::Kind::Room || r.kind == Root::Kind::Halls; }

}  // namespace

u32 name_hash(const char* name, u32 before) {
    u32 h = before ^ 2166136261u;
    for (; *name; name++) h = (h ^ u8(*name)) * 16777619u;
    return (h ^ '/') * 16777619u;
}

// ---- list

void write_list(const Survey& survey, std::vector<u8>& out, std::vector<int>& order) {
    std::vector<std::vector<int>> below(survey.roots.size());
    for (size_t i = 0; i < survey.things.size(); i++)
        if (size_t root = survey.things[i].root; root < below.size()) below[root].push_back(int(i));

    order.clear();
    out.clear();
    Writer w(out);
    w.u8(kFormat);
    w.varint(survey.roots.size());
    for (size_t r = 0; r < survey.roots.size(); r++) {
        const Root& root = survey.roots[r];
        w.u8(u8(root.kind));
        w.varint(root.room);
        w.varint(root.entrance);
        w.u32(root.name);
        w.vec3_mm(root.at, {});
        w.varint(below[r].size());
        for (int i : below[r]) {
            const Found& f = survey.things[size_t(i)];
            w.u8(u8(f.cls));
            w.u32(f.path);
            w.vec3_mm(f.at, {});
            for (size_t v = 0; v < rules_of(f.cls).values.size(); v++) w.varint(f.values[v]);
            order.push_back(i);
        }
    }
}

bool read_list(Bytes bytes, Survey& out) {
    out = {};
    Reader r(bytes);
    if (r.u8() != kFormat) return false;
    const size_t roots = r.count(kMostRoots);
    for (size_t i = 0; r.ok() && i < roots; i++) {
        Root root;
        root.kind = r.enumeration(Root::Kind::Halls);
        root.room = u16(r.count(0xFFFF));
        root.entrance = u16(r.count(0xFFFF));
        root.name = r.u32();
        root.at = r.vec3_mm({});
        const size_t things = r.count(kMostThings);
        for (size_t k = 0; r.ok() && k < things; k++) {
            Found f;
            f.cls = r.enumeration(Class::Crate);
            f.root = u32(i);
            f.path = r.u32();
            f.at = r.vec3_mm({});
            const auto values = rules_of(f.cls).values;
            for (size_t v = 0; v < values.size(); v++) {
                f.values[v] = r.varint();
                if (f.values[v] > values[v].most) r.fail();
            }
            if (out.things.size() >= kMostThings) r.fail();
            if (r.ok()) out.things.push_back(f);
        }
        if (r.ok()) out.roots.push_back(root);
    }
    if (r.done()) return true;
    out = {};
    return false;
}

std::vector<Key> keys_of(const Survey& list) {
    std::vector<u64> roots;
    for (const Root& r : list.roots) roots.push_back(root_name(r));
    std::vector<Key> keys;
    std::unordered_map<Key, u32> used;
    for (const Found& f : list.things) {
        const Key name = Digest().add(roots[f.root]).add(u64(f.cls)).add(f.path).value();
        const u32 before = used[name]++;
        Key key = before ? part_key(name, 0x10000 + before) : name;
        keys.push_back(key ? key : 1);
    }
    return keys;
}

// ---- comparison

Comparison compare(const Survey& mine, const Survey& list, bool generated) {
    Comparison c;
    c.mine.assign(list.things.size(), -1);
    c.theirs.assign(mine.things.size(), -1);
    const auto match = [&](int own, int theirs) {
        c.mine[size_t(theirs)] = own;
        c.theirs[size_t(own)] = theirs;
    };

    // Roots: first those that say who they are, then by place.
    std::vector<int> root_of(list.roots.size(), -1);  // the host's root → ours
    std::vector<char> taken(mine.roots.size(), 0);
    const auto same_root = [&](size_t own, size_t theirs) {
        const Root &a = mine.roots[own], &b = list.roots[theirs];
        if (a.name != b.name) return -1.0f;
        if (a.kind == Root::Kind::Scene || b.kind == Root::Kind::Scene) return a.kind == b.kind ? 0.0f : -1.0f;
        if ((is_place(a) || is_place(b)) && (a.kind != b.kind || a.room != b.room)) return -1.0f;
        return distance(a.at, b.at);
    };
    const auto pair_roots = [&](auto&& wanted) {
        std::vector<int> a, b;
        for (size_t i = 0; i < mine.roots.size(); i++)
            if (!taken[i]) a.push_back(int(i));
        for (size_t i = 0; i < list.roots.size(); i++)
            if (root_of[i] < 0) b.push_back(int(i));
        pair_nearest(a, b, kSameRoot, [&](int i, int k) { return wanted(mine.roots[size_t(i)], list.roots[size_t(k)]) ? same_root(size_t(i), size_t(k)) : -1.0f; },
                     [&](int i, int k) {
                         root_of[size_t(k)] = i;
                         taken[size_t(i)] = 1;
                     });
    };
    pair_roots([](const Root& a, const Root& b) { return a.kind == b.kind && a.kind != Root::Kind::Loose && a.room == b.room && a.entrance == b.entrance; });
    pair_roots([](const Root&, const Root&) { return true; });

    // Things below two roots that belong together: by name; several of the same name by place.
    const auto name_in_root = [](const Found& f) { return Digest().add(u64(f.cls)).add(f.path).value(); };
    const auto apart = [&](int own, int theirs) {
        const Found &a = mine.things[size_t(own)], &b = list.things[size_t(theirs)];
        return a.cls == b.cls ? distance(a.at, b.at) : -1.0f;
    };
    struct Group {
        std::vector<int> own, theirs;
    };
    std::vector<std::unordered_map<u64, Group>> groups(mine.roots.size());
    for (size_t i = 0; i < mine.things.size(); i++)
        if (size_t root = mine.things[i].root; root < groups.size()) groups[root][name_in_root(mine.things[i])].own.push_back(int(i));
    for (size_t i = 0; i < list.things.size(); i++)
        if (int root = root_of[list.things[i].root]; root >= 0) groups[size_t(root)][name_in_root(list.things[i])].theirs.push_back(int(i));
    for (auto& of_root : groups)
        for (auto& [name, g] : of_root) {
            if (g.own.size() == 1 && g.theirs.size() == 1) match(g.own[0], g.theirs[0]);
            else if (COOP_MUT("equal_names_by_order"))
                for (size_t i = 0; i < std::min(g.own.size(), g.theirs.size()); i++) match(g.own[i], g.theirs[i]);
            else pair_nearest(g.own, g.theirs, kSamePlace, apart, match);
        }

    // What is left: whatever of the same class stands in the same place.
    std::vector<int> own_left, theirs_left;
    for (size_t i = 0; i < c.theirs.size(); i++)
        if (c.theirs[i] < 0) own_left.push_back(int(i));
    for (size_t i = 0; i < c.mine.size(); i++)
        if (c.mine[i] < 0) theirs_left.push_back(int(i));
    int by_place = 0;
    if (!COOP_MUT("no_match_by_place"))
        pair_nearest(own_left, theirs_left, kSamePlace, apart, [&](int own, int theirs) {
            match(own, theirs);
            by_place++;
        });

    int missing = 0, extra = 0;
    std::vector<std::string> lines;
    const auto line = [&](const char* what, const Found& f, const std::vector<Root>& roots) {
        if (lines.size() >= kMostReportLines) return;
        const Root& r = roots[f.root];
        lines.push_back(text("%s: %s at %.2f %.2f %.2f, %s %d", what, rules_of(f.cls).name, double(f.at.x), double(f.at.y), double(f.at.z),
                             r.kind == Root::Kind::Room ? "room" : r.kind == Root::Kind::Door ? "door of room" : "outside of rooms", int(r.room)));
    };
    int places = 0, theirs_alone = 0, mine_alone = 0;
    const auto look = [&](const Root& r, bool known, int& alone, const char* whose) {
        if (known) return;
        alone++;
        if (lines.size() < kMostReportLines)
            lines.push_back(text("%s %d is another one: %s %08x at %.2f %.2f %.2f", r.kind == Root::Kind::Room ? "room" : "halls of storey", int(r.room), whose, r.name, double(r.at.x),
                                 double(r.at.y), double(r.at.z)));
    };
    for (size_t i = 0; i < list.roots.size(); i++)
        if (is_place(list.roots[i])) {
            places++;
            look(list.roots[i], root_of[i] >= 0, theirs_alone, "at the host");
        }
    for (size_t i = 0; i < mine.roots.size(); i++)
        if (is_place(mine.roots[i])) look(mine.roots[i], taken[i] != 0, mine_alone, "here");
    for (size_t i = 0; i < c.mine.size(); i++)
        if (c.mine[i] < 0) {
            missing++;
            line("only at the host", list.things[i], list.roots);
        }
    for (size_t i = 0; i < c.theirs.size(); i++)
        if (c.theirs[i] < 0) {
            extra++;
            line("only here", mine.things[i], mine.roots);
        }

    c.differences = missing + extra;
    c.other_places = std::max(theirs_alone, mine_alone);
    const int unlike = c.other_places + (COOP_MUT("things_make_another_level") ? c.differences : 0);
    if (generated && unlike > std::max(kFewPlaces, places / 10)) c.verdict = Level::Different;
    else c.verdict = c.other_places + c.differences + by_place > 0 ? Level::Repaired : Level::Same;
    c.report.push_back(text("level: %d things in %d rooms and halls at the host; %d of these places are other ones here, %d things are missing, %d too many, %d were matched by place",
                            int(list.things.size()), places, c.other_places, missing, extra, by_place));
    c.report.insert(c.report.end(), lines.begin(), lines.end());
    return c;
}

}  // namespace coop::world
