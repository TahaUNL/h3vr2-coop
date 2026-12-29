// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/FMODUnity/EventReference.hpp"
#include "gen/Footlong/Audio.hpp"
#include "gen/Footlong/BreakableProp.hpp"
#include "gen/Footlong/ComplexTarget.hpp"
#include "gen/Footlong/HitSummary.hpp"
#include "gen/Footlong/PaperTarget.hpp"
#include "gen/Footlong/PaperTargetDisplay.hpp"
#include "gen/Footlong/PaperTarget_Hit.hpp"
#include "gen/Footlong/PopTarget.hpp"
#include "gen/Footlong/PracticalShootingChallenge.hpp"
#include "gen/Footlong/SimpleRespawningBullseye.hpp"
#include "gen/Footlong/SimpleRespawningBullseye_TargetState.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.PhysicsModule/Rigidbody.hpp"
#include "il2/il2.hpp"

#include "game/ranges/glue/targets.hpp"

#include <algorithm>
#include <cmath>

namespace coop::ranges::glue {

using ::game::BreakableProp;
using ::game::ComplexTarget;
using ::game::PaperTarget;
using ::game::PaperTarget_Hit;
using ::game::PaperTargetDisplay;
using ::game::PopTarget;
using ::game::SimpleRespawningBullseye;
using State = ::game::SimpleRespawningBullseye_TargetState;

struct SceneTargets::Spot {
    Class cls = Class::Steel;
    // Steel
    il2::Handle<SimpleRespawningBullseye> steel;
    il2::Handle<::game::Transform> transform;
    Vec3 built;  // where the scene has put it: none of the places of its list
    // Paper
    il2::Handle<PaperTargetDisplay> display;
    il2::Handle<PaperTarget> paper;
    // Scored, Forbidden
    il2::Handle<ComplexTarget> scored;
    // Falls: one of the two
    il2::Handle<PopTarget> steel_plate;
    il2::Handle<BreakableProp> plate;
};

SceneTargets::SceneTargets() = default;
SceneTargets::~SceneTargets() = default;
void SceneTargets::forget() { spots_.clear(); }

namespace {

/// Names from the root of the scene.
std::string path_of(::game::Transform* t) {
    std::string path;
    for (; t != nullptr; t = il2::fast::parent(t)) path = il2::name_of(t) + (path.empty() ? "" : "/" + path);
    return path;
}

void play(::game::EventReference sound, ::game::Transform* where) {
    if (::game::Audio* audio = ::game::Audio::I(); il2::alive(audio)) audio->PlaySound(sound, where);
}

// ---- steel. Hit, it goes down and comes up at XOffsets[posIndex + 1] of the world, in the row of BasePos.

int places(SimpleRespawningBullseye* b) { return b->XOffsets().get() ? b->XOffsets()->size() : 0; }

Vec3 place(SimpleRespawningBullseye* b, int index) {
    const Vec3 row = b->BasePos();
    return {(*b->XOffsets())[index], row.y, row.z};
}

bool same_place(Vec3 a, Vec3 b) { return distance_sq(a, b) < 0.01f * 0.01f; }

/// Only this kind goes from place to place by a rule. One that jumps about at random, or that does not come back, is part of
/// something else.
bool shared(SimpleRespawningBullseye* b) {
    const int n = places(b);
    return n > 0 && n < 100 && !b->randomizeAllAxis() && !b->useLocalPosition() && !b->DoNotRespawn() && !b->UsedInMPOCSequence();
}

bool read_steel(SimpleRespawningBullseye* b, ::game::Transform* t, Look& out) {
    const int n = places(b), at = b->posIndex();
    if (at < 0 || at >= n) return false;
    if (b->TState() == State::DeSpawning) out.place = u8(1 + (at + 1) % n);
    else if (at != 0 || same_place(il2::fast::position(t), place(b, 0))) out.place = u8(1 + at);
    else out.place = 0;  // never hit: its index is the first one, but it stands somewhere else
    return true;
}

void show_steel(SimpleRespawningBullseye* b, ::game::Transform* t, Vec3 built, const Look& look, bool hit) {
    const int n = places(b), to = std::clamp(int(look.place), 0, n) - 1;
    if (hit && to >= 0) {
        b->posIndex() = (to + n - 1) % n;  // from there the game itself takes it on
        const ::game::HitSummary unread{};
        b->OnHit(unread);
        return;
    }
    b->posIndex() = std::max(to, 0);
    il2::fast::set_position(t, to < 0 ? built : place(b, to));
    b->TState() = State::Spawned;
    b->SpawnLerp() = 1;
    b->Rescale();
}

// ---- the sheet. PaperTarget keeps its last hits in a ring.

void read_holes(PaperTarget* paper, Look& out) {
    il2::Array<PaperTarget_Hit>* ring = paper->_hits();
    const int n = ring ? ring->size() : 0, count = std::clamp(paper->_hitCount(), 0, n);
    const int first = count < n ? 0 : paper->_nextHitIndex();
    for (int i = std::max(count - Look::kHoles, 0); i < count; i++) {
        const PaperTarget_Hit& h = (*ring)[(first + i) % n];
        out.add(Hole::of(h.Position, h.MeanSpread, h.ScoreNormalized, h.ProjectileCount));
    }
}

void show_holes(PaperTargetDisplay* display, PaperTarget* paper, const Look& look) {
    il2::Array<PaperTarget_Hit>* ring = paper->_hits();
    const int n = ring ? ring->size() : 0, count = std::min(int(look.count), n), left_out = look.count - count;
    if (count == 0) {
        display->ClearHits();
        return;
    }
    // Everything that the game derives from a hit is written with it: the sheet shows the place, the board the share.
    const Vec2 size = paper->TargetDimensions();
    const float across = std::sqrt(size.x * size.x + size.y * size.y);
    for (int i = 0; i < n; i++) {
        PaperTarget_Hit h{};
        if (i < count) {
            const Hole& hole = look.holes[size_t(left_out + i)];
            h.Position = hole.at();
            h.PositionNormalized = {h.Position.x / size.x + 0.5f, h.Position.y / size.y + 0.5f};
            h.ProjectileCount = hole.bullets;
            h.MeanSpread = hole.spread_m();
            h.MeanSpreadNormalized = h.MeanSpread / across;
            h.ScoreNormalized = hole.score_1();
        }
        (*ring)[i] = h;
    }
    paper->_hitCount() = count;
    paper->_nextHitIndex() = count % n;
    paper->UpdateHitDisplay();
    display->UpdateDisplay();
}

// ---- zones. ComplexTarget keeps the letters of the best two.

constexpr const char* kLetters[] = {"", "A", "C", "D"};

int zone_of(const il2::String* letter) {
    const auto text = letter ? letter->view() : std::u16string_view();
    return text == u"A" ? 1 : text == u"C" ? 2 : text == u"D" ? 3 : 0;
}

void read_zones(ComplexTarget* t, Look& out) {
    if (t->isNoShoot()) {
        out.place = t->totalNoShoot() > 0;
        return;
    }
    int best[2] = {}, n = 0;
    if (il2::List<il2::String*>* hits = t->hits())  // sorted; none before its Start
        for (il2::String* letter : *hits)
            if (n < 2) best[n++] = zone_of(letter);
    out.place = zones(best[0], best[1]);
}

void show_zones(ComplexTarget* t, const Look& look, bool hit) {
    if (look.place == 0) {
        t->Reset();
        return;
    }
    if (t->isNoShoot()) {
        t->EvaluateHit(il2::fast::position(t->get_transform()));  // it has no zones: any hit makes it glow for good
        t->totalNoShoot() = std::max(t->totalNoShoot(), 1);
        if (hit) play(t->OnNoHitSound(), t->get_transform());
        return;
    }
    auto* hits = il2::List<il2::String*>::New();
    for (const int zone : {look.place & 3, look.place >> 2})
        if (zone) hits->Add(kLetters[zone]);
    t->hits() = hits;
    t->totalHits() = hits->size();
    t->UpdateGlow();
    if (hit) play(t->OnHitSound(), t->get_transform());
}

/// Of a course: every hit on it costs, and the game counts them.
void show_forbidden(ComplexTarget* t, int hits, bool hit) {
    if (hits == 0) {
        t->Reset();
        return;
    }
    t->EvaluateHit(il2::fast::position(t->get_transform()));
    t->totalNoShoot() = hits;
    if (hit) play(t->OnNoHitSound(), t->get_transform());
}

// ---- steel that falls, and plates. How often they were hit is counted with the shots (ShotCount::struck).

constexpr float kFallen = -88;  // degrees. It lies at -90 and counts as fallen from -60 on

void show_steel_plate(PopTarget* p, bool down) {
    if (!down) {
        p->ResetTarget();
        return;
    }
    // All of them hang on a hinge along x through their own origin. The game sees where it is in its next Update, and starts what the fall
    // of this one sets off.
    ::game::Transform* t = p->get_transform();
    const Quat lies = p->defaultRot() * axis_angle({1, 0, 0}, kFallen * kDegToRad);
    il2::fast::set_rotation(t, lies);
    if (auto* body = il2::get_component<::game::Rigidbody>(p)) {
        il2::fast::set_rotation(body, lies);
        if (!il2::fast::kinematic(body)) {
            il2::fast::set_velocity(body, {});
            il2::fast::set_angular_velocity(body, {});
        }
    }
    p->scored() = true;
}

void show_plate(BreakableProp* p, bool broken) {
    if (!broken) {
        p->Reset();
        return;
    }
    p->Break();
}

}  // namespace

// ----

std::vector<Found> SceneTargets::survey() {
    spots_.clear();
    std::vector<Found> found;
    for (SimpleRespawningBullseye* b : *il2::find_objects<SimpleRespawningBullseye>()) {
        if (!il2::alive(b) || !shared(b)) continue;
        Spot s;
        s.cls = Class::Steel;
        s.steel = b;
        s.transform = b->get_transform();
        s.built = il2::fast::position(s.transform);
        // Somebody has hit it before this machine looked: then it is not where it was built. The scene keeps that place in
        // SpawnBoundMax, which the game needs for targets that jump about.
        for (int i = 0; i < places(b); i++)
            if (same_place(s.built, place(b, i))) {
                s.built = {b->SpawnBoundMax().x, b->BasePos().y, b->BasePos().z};
                break;
            }
        found.push_back({.cls = s.cls, .path = path_of(s.transform), .at = b->BasePos(), .places = u8(places(b)), .look = {}});
        spots_.push_back(std::move(s));
    }
    for (PaperTargetDisplay* d : *il2::find_objects<PaperTargetDisplay>()) {
        if (!il2::alive(d) || !il2::alive(d->_paperTarget().get()) || !d->_targetDistances().get() || d->_targetDistances()->size() == 0) continue;
        Spot s;
        s.cls = Class::Paper;
        s.display = d;
        s.paper = d->_paperTarget();
        const int stops = std::min(d->_targetDistances()->size(), 200);
        Look built;
        built.place = u8(std::clamp(d->_targetInitialDistanceIndex(), 0, stops - 1));
        ::game::Transform* t = d->get_transform();
        found.push_back({.cls = s.cls, .path = path_of(t), .at = il2::fast::position(t), .places = u8(stops - 1), .look = built});
        spots_.push_back(std::move(s));
    }
    for (ComplexTarget* c : *il2::find_objects<ComplexTarget>()) {
        // Those of a course belong to whoever shoots it.
        if (!il2::alive(c) || il2::get_component_in_parent<::game::PracticalShootingChallenge>(c, true)) continue;
        Spot s;
        s.cls = Class::Scored;
        s.scored = c;
        ::game::Transform* t = c->get_transform();
        found.push_back({.cls = s.cls, .path = path_of(t), .at = il2::fast::position(t), .places = c->isNoShoot() ? u8(1) : zones(3, 3), .look = {}});
        spots_.push_back(std::move(s));
    }
    return found;
}

std::vector<Found> SceneTargets::survey(::game::PracticalShootingChallenge* course) {
    spots_.clear();
    std::vector<Found> found;
    const auto add = [&](Class cls, ::game::Component* one, u8 places) {
        ::game::Transform* t = one->get_transform();
        found.push_back({.cls = cls, .path = il2::name_of(t), .at = il2::fast::position(t), .places = places, .look = {}});
        Spot s;
        s.cls = cls;
        spots_.push_back(std::move(s));
        return &spots_.back();
    };
    if (course->complexTargets().get())
        for (ComplexTarget* c : *course->complexTargets()) add(c->isNoShoot() ? Class::Forbidden : Class::Scored, c, c->isNoShoot() ? u8(255) : zones(3, 3))->scored = c;
    if (course->popTargets().get())
        for (PopTarget* p : *course->popTargets()) add(Class::Falls, p, 1)->steel_plate = p;
    if (course->breakableProps().get())
        for (BreakableProp* p : *course->breakableProps()) add(Class::Falls, p, 1)->plate = p;
    return found;
}

bool SceneTargets::read(int target, Look& out) {
    if (target < 0 || target >= int(spots_.size())) return false;
    const Spot& s = spots_[size_t(target)];
    out = {};
    switch (s.cls) {
        case Class::Steel: return s.steel.live() && read_steel(s.steel, s.transform, out);
        case Class::Paper:
            if (!s.display.live() || !s.paper.live()) return false;
            out.place = u8(std::clamp(s.display->_targetTargetPosIndex(), 0, 255));
            read_holes(s.paper, out);
            return true;
        case Class::Scored:
            if (!s.scored.live()) return false;
            read_zones(s.scored, out);
            return true;
        case Class::Forbidden:
            if (!s.scored.live()) return false;
            out.place = u8(std::clamp(s.scored->totalNoShoot(), 0, 255));
            return true;
        case Class::Falls:
            if (PopTarget* p = s.steel_plate.live()) out.place = p->scored();
            else if (BreakableProp* b = s.plate.live()) out.place = b->Broken_backing();
            else return false;
            return true;
    }
    return false;
}

void SceneTargets::show(int target, const Look& look, bool hit) {
    if (target < 0 || target >= int(spots_.size())) return;
    const Spot& s = spots_[size_t(target)];
    switch (s.cls) {
        case Class::Steel:
            if (s.steel.live()) show_steel(s.steel, s.transform, s.built, look, hit);
            break;
        case Class::Paper: {
            if (!s.display.live() || !s.paper.live()) break;
            s.display->_targetTargetPosIndex() = std::min(int(look.place), s.display->_targetDistances()->size() - 1);  // it drives there
            Look now;
            now.place = look.place;
            read_holes(s.paper, now);
            if (!(now == look)) show_holes(s.display, s.paper, look);
            break;
        }
        case Class::Scored:
            if (s.scored.live()) show_zones(s.scored, look, hit);
            break;
        case Class::Forbidden:
            if (s.scored.live()) show_forbidden(s.scored, look.place, hit);
            break;
        case Class::Falls:
            if (PopTarget* p = s.steel_plate.live()) show_steel_plate(p, look.place != 0);
            else if (BreakableProp* b = s.plate.live()) show_plate(b, look.place != 0);
            break;
    }
}

}  // namespace coop::ranges::glue
