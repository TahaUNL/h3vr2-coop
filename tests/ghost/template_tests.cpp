// Reading a prefab, and finding its parts again in a live item.
#include "fake_game.hpp"

using namespace coop;
using namespace coop::ghost;
using namespace coop::ghost::test;

namespace {

/// Root with a frame, a slide with an extractor and a pin, and a sling that dangles.
struct Pistol {
    Scene scene;
    Prefab prefab;
    Handle frame, slide, extractor, pin, sling, muzzle, hidden;

    Handle draw(Handle parent, const char* name, Pose local, Asset mesh, bool active = true) {
        const Handle h = scene.add(parent, name, local);
        scene.at(h).drawing = std::make_unique<Drawing>();
        scene.at(h).drawing->mesh = mesh;
        scene.at(h).drawing->material = 500;
        scene.at(h).active = active;
        return h;
    }
    Pistol() {
        prefab.root = scene.add(0, "Pistol");
        frame = draw(prefab.root, "Frame", {}, 1);
        slide = draw(prefab.root, "Slide", {{0, 0.05f, 0.01f}, axis_angle({1, 0, 0}, 0.2f)}, 2);
        extractor = draw(slide, "Extractor", {{0.01f, 0, 0.02f}, {}}, 3);
        pin = draw(slide, "Pin", {{0, 0.01f, 0}, {}}, 4, false);
        sling = draw(scene.add(prefab.root, "Joint", {{0, -0.05f, 0}, {}}), "Ring", {}, 5);
        muzzle = scene.add(slide, "Muzzle", {{0, 0, 0.12f}, {}});
        hidden = draw(prefab.root, "Pocket", {}, 6);
        find_renderers(scene, prefab, prefab.root);
        prefab.findings.muzzles = {muzzle};
        prefab.findings.dangling_below = {scene.at(sling).parent};
        prefab.findings.private_below = {hidden};
        prefab.findings.meshes = {3, 77};
    }
};

TEST(Template_SaysWhereThePartsAre) {
    Pistol p;
    const Template t = describe(p.scene, p.prefab.root, p.prefab.findings);
    REQUIRE(t.parts.size() == 7);  // six renderers and the muzzle
    CHECK(t.parts[2].rest == p.scene.world(p.extractor));
    CHECK(t.parts[2].visible && !t.parts[3].visible);
    CHECK(t.parts[4].dangling && !t.parts[0].dangling);
    CHECK(t.parts[5].kind == PartKind::Never && !t.parts[5].visible);
    CHECK_EQ(t.muzzle(0), 6);
    CHECK_EQ(t.muzzle(1), -1);
    CHECK(t.parts[6].kind == PartKind::Anchor && t.parts[6].rest == p.scene.world(p.muzzle));
    // Meshes of the parts first, then what else they can be given, everything once.
    CHECK((t.meshes == std::vector<Asset>{1, 2, 3, 4, 5, 6, 77}));
    CHECK_EQ(t.parts[2].mesh, 2);
    CHECK_EQ(t.materials.size(), 1u);
}

TEST(Template_RendererOnTheItemItself) {
    Scene scene;
    Prefab p;
    p.root = scene.add(0, "Knife", {{5, 6, 7}, axis_angle({0, 1, 0}, 1)});
    scene.at(p.root).drawing = std::make_unique<Drawing>();
    scene.at(p.root).active = false;  // the item's own switch says nothing about how it looks
    find_renderers(scene, p, p.root);
    const Template t = describe(scene, p.root, p.findings);
    REQUIRE(t.parts.size() == 1);
    CHECK(t.parts[0].node == kRoot && t.parts[0].visible && t.parts[0].rest == Pose{});
}

/// A backpack: its parts are copied to a link of the body, relative to their object.
TEST(Template_HardPartsOfClothes) {
    Scene scene;
    Prefab p;
    p.root = scene.add(0, "Backpack");
    const Handle shell = scene.add(p.root, "Shell", {{0.3f, 1, 2}, axis_angle({0, 1, 0}, 1)});
    const Handle flap = scene.add(shell, "Flap", {{0, 0.2f, 0}, axis_angle({1, 0, 0}, 0.5f)}, {2, 2, 2});
    const Handle strap = scene.add(shell, "Strap"), hidden = scene.add(shell, "Hidden"), other = scene.add(p.root, "Other");
    for (Handle h : {shell, flap, strap, hidden, other}) scene.at(h).drawing = std::make_unique<Drawing>();
    scene.at(shell).active = false;  // the object itself is switched on when it is worn
    scene.at(strap).drawing->enabled = false;
    scene.at(hidden).active = false;
    find_renderers(scene, p, p.root);
    p.findings.attaches = {{shell, u8(2)}};
    const Template t = describe(scene, p.root, p.findings);
    REQUIRE(t.attaches.size() == 1 && t.attaches[0].link == 2);
    const std::vector<Piece> pieces = pieces_of(t, t.attaches[0]);
    REQUIRE(pieces.size() == 2);
    CHECK(p.renderers[size_t(pieces[0].part)] == shell && pieces[0].pose == Pose{});
    CHECK(p.renderers[size_t(pieces[1].part)] == flap && distance(pieces[1].pose.p, {0, 0.2f, 0}) < 1e-6f && pieces[1].scale.x == 2);
    CHECK(degrees(pieces[1].pose.q, axis_angle({1, 0, 0}, 0.5f)) < 0.01f);
}

TEST(Template_TooManyRenderersAreLeftOut) {
    Scene scene;
    Prefab p;
    p.root = scene.add(0, "Door");
    for (int i = 0; i < 120; i++) scene.at(scene.add(p.root, "Pane")).drawing = std::make_unique<Drawing>();
    find_renderers(scene, p, p.root);
    p.findings.muzzles = {p.renderers[0]};
    const Template t = describe(scene, p.root, p.findings);
    CHECK_EQ(t.parts.size(), size_t(kMostParts));
    CHECK_EQ(t.muzzle(0), kMostParts - 1);
}

TEST(Template_ThingsOutsideTheItemDoNotCount) {
    Scene scene;
    Prefab p;
    p.root = scene.add(0, "Item");
    const Handle other = scene.add(0, "Other");
    p.findings.renderers.push_back({other});
    p.findings.stacks = {other};
    p.findings.movers = {0, other};
    const Template t = describe(scene, p.root, p.findings);
    CHECK(t.parts[0].kind == PartKind::Never);
    CHECK(find_nodes(t, scene, p.root, std::vector<Handle>{0, other}).empty());
}

/// Every transform that matters is found again, also after parts have left, in any order and with equal names.
TEST(Template_BindFindsEveryPart) {
    int bound = 0, left = 0;
    for (u32 seed = 0; seed < 400; seed++) {
        Random random(seed);
        Scene scene;
        const Prefab p = make_prefab(scene, random, 30);
        const Template t = describe(scene, p.root, p.findings);
        Instance item = instantiate(scene, p);
        for (Handle h : p.can_leave) {
            if (random.chance(0.5) || !scene.alive(item.twin.at(h))) continue;
            left++;
            const Handle part = item.twin.at(h), home = scene.at(part).parent;
            if (random.chance(0.3)) scene.destroy(part);
            else scene.move_to(part, random.chance(0.5) ? 0 : scene.add(0, "Affixment Root"));
            if (scene.alive(part) && random.chance(0.3)) scene.move_to(part, home);  // now it is the last child
        }
        std::vector<Handle> movers;
        for (Handle h : p.can_leave) movers.push_back(scene.alive(item.twin.at(h)) ? item.twin.at(h) : 0);
        const std::vector<Handle> nodes = find_nodes(t, scene, item.root, movers);
        for (size_t i = 0; i < p.renderers.size(); i++) {
            const Handle is = item.twin.at(p.renderers[i]);
            const i16 node = t.parts[i].node;
            const Handle found = node == kRoot ? item.root : nodes[size_t(node)];
            CHECK_MSG(found == (scene.alive(is) ? is : 0), "seed %u, part %d", seed, int(i));
            bound++;
        }
    }
    CHECK(bound > 3000 && left > 400);
}

}  // namespace
