// What it costs: no memory is asked for while a gun fires, and little time.
#include <chrono>
#include <cstdlib>
#include <new>

#include "pistol.hpp"

using namespace coop;
using namespace coop::ghost;
using namespace coop::ghost::test;

#ifndef __SANITIZE_ADDRESS__
namespace {
int g_allocations = 0;
}
void* operator new(size_t size) {
    g_allocations++;
    if (void* p = std::malloc(size)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, size_t) noexcept { std::free(p); }
#else
namespace {
int g_allocations = 0;
}
#endif

namespace {

/// A gun with many parts that fires on full automatic; both sides of it.
struct Firing {
    Scene scene;
    Prefab prefab, round = make_round_prefab(scene, 2000);
    std::vector<Handle> bolt_group;
    FakeSource source{scene};
    std::unique_ptr<PrefabStore> store;
    Template model;
    Instance item;
    std::unique_ptr<FakeItem> live;
    std::unique_ptr<Capture> capture;
    std::unique_ptr<FieldWriter> writer;
    NotePad pad;
    FakeCanvas canvas;
    std::unique_ptr<Picture> picture;
    std::vector<SpentCase> cases;
    double now = 10;
    int tick = 0;

    Firing() {
        prefab.root = scene.add(0, "Rifle");
        const auto draw = [&](Handle parent, const char* name, Vec3 at) {
            const Handle h = scene.add(parent, name, {at, {}});
            scene.at(h).drawing = std::make_unique<Drawing>();
            scene.at(h).drawing->mesh = 100 + Asset(h);
            scene.at(h).drawing->material = 5;
            return h;
        };
        const Handle carrier = draw(prefab.root, "Carrier", {0, 0.05f, 0});
        bolt_group = {carrier};
        for (int i = 0; i < 9; i++) draw(carrier, "BoltPart", {0.01f * float(i), 0, 0.02f});
        for (int i = 0; i < 18; i++) draw(scene.add(prefab.root, "Group", {{0, 0.01f * float(i), 0}, {}}), "Part", {0, 0, 0.01f});
        const Handle well = scene.add(prefab.root, "Magazine", {{0, -0.05f, 0}, {}});
        prefab.stacks = prefab.findings.stacks = {well};
        prefab.findings.muzzles = {scene.add(prefab.root, "Muzzle", {{0, 0.05f, 0.4f}, {}})};
        prefab.findings.see_through = true;
        find_renderers(scene, prefab, prefab.root);
        source.shelves[1].prefab = &prefab;
        source.shelves[10].prefab = &round;
        store = std::make_unique<PrefabStore>(source);
        model = describe(scene, prefab.root, prefab.findings);
        item = instantiate(scene, prefab);
        live = std::make_unique<FakeItem>(scene, model, item);
        capture = std::make_unique<Capture>(model);
        writer = std::make_unique<FieldWriter>(model);
        picture = std::make_unique<Picture>(*store, Item(1), canvas);
        for (int i = 0; i < 72 * 30; i++) frame();  // until every buffer has had its largest content
        REQUIRE(picture->complete());
    }

    void frame() {
        now += 1.0 / 72;
        const double cycle = std::fmod(now, 0.075) / 0.075;
        const int fired = int(now / 0.075) % 60;
        if (int(item.magazines[0].shells.size()) != 60 - fired) item.magazines[0].shells.assign(size_t(60 - fired), {10, false});
        scene.at(item.twin.at(bolt_group[0])).local.p.z = -0.06f * float(cycle < 0.7 ? std::sin(cycle / 0.7 * kPi) : 0);
        item.rounds[0] = {10, cycle > 0.8, item.root, {{0, 0.05f, 0.1f}, {}}};
        if (cycle > 0.1 && cycle < 0.6) item.rounds[0] = {};
        if (tick++ % 2 == 0) {
            const auto start = std::chrono::steady_clock::now();
            const GhostState& state = capture->read(*live);
            capture_time += seconds_since(start);
            writer->write(state, now, *this);
            owner_time += seconds_since(start);
        }
        store->update(now);
        if (picture->has_work()) picture->work({now - 0.05, now});
        if (canvas.parts.empty() && picture->model()) canvas.begin(*picture->model());
        const auto start = std::chrono::steady_clock::now();
        if (picture->complete()) {
            picture->update({now - 0.05, now});
            picture->place({{float(now), 0, 0}, {}}, 1);
            picture->show(true);
            picture->take_cases(cases);
        }
        viewer_time += seconds_since(start);
        frames++;
    }
    double capture_time = 0, owner_time = 0, viewer_time = 0;
    int frames = 0;
    size_t bytes = 0, values = 0;  // written

private:
    static double seconds_since(std::chrono::steady_clock::time_point start) {
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    }

public:
    /// The registry: hands everything over at once. Keeps its memory.
    operator FieldPort&() { return *direct_; }

private:
    struct DirectPort final : public FieldPort {
        Firing& f;
        std::array<std::vector<u8>, 256> states, streams;
        explicit DirectPort(Firing& firing) : f(firing) {
            for (auto& v : states) v.reserve(4096);
            for (auto& v : streams) v.reserve(64);
        }
        Bytes state(rep::FieldId i) override { return states[i]; }
        Bytes stream(rep::FieldId i) override { return streams[i]; }
        bool set_state(std::span<const rep::FieldValue> fields) override {
            for (auto& v : fields) states[v.field].assign(v.value.begin(), v.value.end()), f.bytes += v.value.size(), f.values++;
            for (auto& v : fields) f.picture->take_state(v.field, states[v.field]);
            return true;
        }
        bool set_stream(rep::FieldId i, Bytes value, double time) override {
            streams[i].assign(value.begin(), value.end());
            f.bytes += value.size(), f.values++;
            return f.picture->take_stream(i, streams[i], time);
        }
    };
    std::unique_ptr<DirectPort> direct_ = std::make_unique<DirectPort>(*this);
};

TEST(Cost_NoMemoryIsAskedForWhileAGunFires) {
    Firing f;
    const int before = g_allocations;
    for (int i = 0; i < 72 * 20; i++) f.frame();
    CHECK_MSG(g_allocations - before == 0, "%d times in 20 seconds", g_allocations - before);
}

TEST(Cost_Time) {
    Firing f;
    f.capture_time = f.owner_time = f.viewer_time = 0;
    f.frames = 0;
    f.bytes = f.values = 0;
    for (int i = 0; i < 72 * 20; i++) f.frame();
    std::printf("    it sends %.0f bytes in %.0f values per second\n", double(f.bytes) / 20, double(f.values) / 20);
    std::printf("    a rifle of %d parts that fires: owner %.1f us per tick (reading %.1f), viewer %.1f us per frame\n", int(f.model.parts.size()),
                f.owner_time / (f.frames / 2) * 1e6, f.capture_time / (f.frames / 2) * 1e6, f.viewer_time / f.frames * 1e6);
    CHECK(f.owner_time / (f.frames / 2) < 0.001);
    CHECK(f.viewer_time / f.frames < 0.001);
}

}  // namespace
