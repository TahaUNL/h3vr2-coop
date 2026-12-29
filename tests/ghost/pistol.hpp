// A pistol made by hand, for tests that want to know exactly what happens.
#pragma once

#include <map>

#include "fake_game.hpp"
#include "game/ghost/writer.hpp"

namespace coop::ghost::test {

struct Pistol {
    enum PartNumber { kFrame, kSlide, kExtractor, kPin, kSling, kPocket, kLabel, kLens, kSpring, kLine, kDot, kMuzzle };

    Scene scene;
    Prefab prefab;
    Handle frame, slide, extractor, pin, joint, sling, muzzle, pocket, label, lens, spring, line, dot, well;
    Template model;

    Handle draw(Handle parent, const char* name, Pose local, PartKind kind, Asset mesh, Asset material) {
        const Handle h = scene.add(parent, name, local);
        scene.at(h).drawing = std::make_unique<Drawing>();
        Drawing& d = *scene.at(h).drawing;
        d.kind = kind, d.mesh = mesh, d.material = material;
        return h;
    }
    Pistol() {
        prefab.root = scene.add(0, "Pistol");
        frame = draw(prefab.root, "Frame", {}, PartKind::Mesh, 1, 50);
        slide = draw(prefab.root, "Slide", {{0, 0.05f, 0.01f}, {}}, PartKind::Mesh, 2, 50);
        extractor = draw(slide, "Extractor", {{0.01f, 0, 0.02f}, {}}, PartKind::Mesh, 3, 50);
        pin = draw(slide, "Pin", {{0, 0.01f, 0}, {}}, PartKind::Mesh, 4, 50);
        scene.at(pin).active = false;
        muzzle = scene.add(slide, "Muzzle", {{0, 0, 0.12f}, {}});
        joint = scene.add(prefab.root, "Joint", {{0, -0.05f, 0}, {}});
        sling = draw(joint, "Ring", {}, PartKind::Mesh, 5, 50);
        pocket = draw(prefab.root, "Pocket", {}, PartKind::Mesh, 6, 50);
        label = draw(prefab.root, "Label", {{0.02f, 0, 0}, {}}, PartKind::Text, 0, 0);
        scene.at(label).drawing->text = "15";
        lens = draw(prefab.root, "Lens", {{0, 0.08f, 0}, {}}, PartKind::Mesh, 7, 60);
        scene.at(lens).drawing->own_material = true;
        spring = draw(prefab.root, "Spring", {{0, 0.04f, 0.05f}, {}}, PartKind::Skinned, 8, 50);
        line = draw(prefab.root, "Laser", {{0, -0.02f, 0.1f}, {}}, PartKind::Line, 0, 0);
        dot = draw(prefab.root, "Dot", {}, PartKind::Dot, 9, 50);
        well = scene.add(prefab.root, "Magazine", {{0, -0.03f, -0.02f}, axis_angle({1, 0, 0}, 0.3f)});
        find_renderers(scene, prefab, prefab.root);
        prefab.stacks = {well};
        Findings& f = prefab.findings;
        f.muzzles = {muzzle};
        f.dangling_below = {joint};
        f.private_below = {pocket};
        f.stacks = {well};
        f.meshes = {20, 21};
        f.materials = {70};
        f.laser_width = 0.002f;
        model = describe(scene, prefab.root, f);
    }

    GhostState rest() const {
        GhostState s;
        make_rest(model, s);
        s.look.labels = {{kLabel, "15"}};
        return s;
    }
    /// A magazine with so many rounds of type 10.
    void load(GhostState& s, int count, bool closed = false) const {
        s.look.stacks[0].shells.assign(size_t(closed ? std::min(count, 2) : count), {10, false});
        s.seats[0].mount = {{0, -0.03f, -0.02f}, axis_angle({1, 0, 0}, 0.3f)};
        s.seats[0].poses.clear();
        for (int i = 0; i < int(s.look.stacks[0].shells.size()); i++) s.seats[0].poses.push_back(seat_pose(prefab, i, count));
    }
    static void slide_back(GhostState& s, float metres) {
        for (int part : {kSlide, kExtractor, kMuzzle}) s.parts[size_t(part)].pose.p.z -= metres;
    }
};

/// A registry that is right here, and remembers what was written in which order.
class NotePad final : public FieldPort {
public:
    struct Stream {
        rep::FieldId field;
        std::vector<u8> bytes;
        double time;
    };
    using States = std::vector<std::pair<rep::FieldId, std::vector<u8>>>;

    Bytes state(rep::FieldId f) override { return states.contains(f) ? Bytes(states[f]) : Bytes{}; }
    Bytes stream(rep::FieldId f) override { return streams.contains(f) ? Bytes(streams[f]) : Bytes{}; }
    bool set_state(std::span<const rep::FieldValue> fields) override {
        if (refuses) return false;
        States all;
        for (const rep::FieldValue& f : fields) {
            states[f.field].assign(f.value.begin(), f.value.end());
            all.emplace_back(f.field, states[f.field]);
            bytes += f.value.size();
        }
        state_calls.push_back(std::move(all));
        return true;
    }
    bool set_stream(rep::FieldId field, Bytes value, double time) override {
        if (refuses) return false;
        CHECK(!value.empty() && value.size() <= rep::kMaxStreamValue);
        streams[field].assign(value.begin(), value.end());
        stream_calls.push_back({field, streams[field], time});
        bytes += value.size();
        return true;
    }
    int count(rep::FieldId field) const {
        return int(std::count_if(stream_calls.begin(), stream_calls.end(), [&](const Stream& s) { return s.field == field; }));
    }
    void clear_notes() {
        stream_calls.clear();
        state_calls.clear();
        bytes = 0;
    }

    std::map<rep::FieldId, std::vector<u8>> states, streams;
    std::vector<Stream> stream_calls;
    std::vector<States> state_calls;
    size_t bytes = 0;
    bool refuses = false;
};

}  // namespace coop::ghost::test
