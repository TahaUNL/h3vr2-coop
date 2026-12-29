#include "game/scene/places.hpp"

#include <algorithm>

#include "base/mutation.hpp"

namespace coop::scene {

namespace {

constexpr std::string_view kPrefix = "extref://footlong.base/";
constexpr float kExitHeight = 2.5f;  // of a tube's exit above the floor
constexpr float kSpacing = 1.61f;    // between two tubes: 1.21 m wide each, and 0.4 m of air

/// Where tubes have room beside the scene's own one: steps to its right, negative to its left, the best first, 0 ends
/// the list. Worked out from the colliders of each scene. The game still has the last word (Port::room_for_tube).
struct Room {
    std::string_view scene;
    float x, z;  // of the tube, when the scene has several
    float spacing;
    std::array<i8, 6> steps;
};
constexpr float kAny = 1e9f;
constexpr Room kRooms[] = {
    {"SceneDef_CertificationRange", kAny, kAny, kSpacing, {1, -1, 2}},
    {"SceneDef_ChallengesRange", kAny, kAny, kSpacing, {}},
    {"Scene/ChallengesRangeLarge", kAny, kAny, kSpacing, {1, -1}},
    {"SceneDef_Hub", 0, 5, kSpacing, {2, -2, 3, -3}},
    {"SceneDef_Hub", 12.99f, -17.29f, kSpacing, {1, -1, -2}},
    {"SceneDef_Hub", 43.37f, -40.18f, kSpacing, {1, -1}},
    {"SceneDef_ProvingGrounds", kAny, kAny, kSpacing, {1, -1, 2, -2, 3, -3}},
    {"Scene/Sandbox_Duney", kAny, kAny, kSpacing, {1, -1, 2, -2, -3}},
    {"SceneDef_Sandbox_Hangar", kAny, kAny, kSpacing, {}},
    {"Scene/Sandbox_IndoorRange", kAny, kAny, kSpacing, {1, -1, -2}},
    {"Scene/Sandbox_SniperRange", kAny, kAny, kSpacing, {1, -1, 2, -2}},
    {"SceneDef_Sandbox_DevScene", kAny, kAny, kSpacing, {2, -2, 3, -3}},
    // Start rooms of the levels: a piece of wall begins two metres beside the tube.
    {"SceneDef_Facility", kAny, kAny, 1.40f, {1, -1}},
};
constexpr Room kUnknown = {"", kAny, kAny, kSpacing, {1, -1, 2, -2, 3, -3}};

std::string_view short_name(std::string_view ref) { return ref.starts_with(kPrefix) ? ref.substr(kPrefix.size()) : ref; }

/// A tube stands upright, whatever its exit says.
Pose upright(const Pose& exit) { return {exit.p, yaw_towards(exit.q * Vec3{0, 0, 1})}; }

}  // namespace

const run::Place* find_place(const run::Places& places, rep::PeerId peer) {
    for (const run::Place& place : places)
        if (place.peer == peer) return &place;
    return nullptr;
}

void PlacePlan::new_world(std::string_view scene) {
    *this = {};
    scene_ = scene;
}

void PlacePlan::anchor(const Pose& exit, double host_time) {
    if (anchored_) return;
    anchored_ = true;
    anchor_ = exit;
    shared_from_ = host_time + kTubeTurn;
    find_spots();
}

void PlacePlan::find_spots() {
    const std::string_view scene = short_name(scene_);
    const Room* room = nullptr;
    for (const Room& r : kRooms)
        if (r.scene == scene && (r.x == kAny || (std::fabs(r.x - anchor_.p.x) < 1 && std::fabs(r.z - anchor_.p.z) < 1))) room = &r;
    if (!room) room = &kUnknown;

    const Pose tube = upright(anchor_);
    for (const i8 step : room->steps)
        if (step != 0) spots_[size_t(spot_count_++)] = tube * Pose{{float(step) * room->spacing, 0, 0}, {}};
    if (scene == "Scene/ChallengesRangeLarge") spots_[size_t(spot_count_++)] = tube * Pose{{3.5f, 0, 2.64f}, {}};  // in front of the kiosk
}

bool PlacePlan::free(Vec3 at, float distance, Pose run::Place::*where) const {
    for (const run::Place& place : places_) {
        if (where == &run::Place::back && !place.shared) continue;
        if (coop::distance((place.*where).p, at) < distance) return false;
    }
    return true;
}

Pose PlacePlan::beside_the_tube(Port& port) const {
    const Pose tube = upright(anchor_);
    constexpr Vec3 kAround[] = {{0.7f, 0, 1.2f}, {-0.7f, 0, 1.2f}, {0, 0, 1.9f}, {0.9f, 0, 1.9f}, {-0.9f, 0, 1.9f}};
    for (const Vec3& offset : kAround)
        if (const auto feet = port.room_to_stand(tube.point(offset - Vec3{0, kExitHeight, 0}), tube); feet && free(*feet, 0.6f, &run::Place::back))
            return {*feet, tube.q};
    return {tube.p - Vec3{0, kExitHeight, 0}, tube.q};
}

double PlacePlan::take_turn(double host_time) {
    const double from = std::max(shared_from_, host_time);
    shared_from_ = from + kTubeTurn;
    return from;
}

bool PlacePlan::somebody_comes(double host_time) const {
    if (wanted_ && !COOP_MUT("enemies_go_by_the_clock")) return true;
    return host_time < shared_from_ && std::any_of(places_.begin(), places_.end(), [](const run::Place& p) { return p.shared; });
}

bool PlacePlan::assign(std::span<const Guest> guests, double host_time, Port& port, bool awaited) {
    if (!anchored_) return false;
    bool changed = false;
    for (size_t i = places_.count; i-- > 0;) {
        const run::Place& place = places_.items[i];
        // (Whoever shares the tube and has to load the scene once more gets his turn when he stands before it again.)
        const auto keeps_it = [&](const Guest& g) { return g.peer == place.peer && (g.in_world || !place.shared || COOP_MUT("comes_back_with_an_old_turn")); };
        if (std::any_of(guests.begin(), guests.end(), keeps_it)) continue;
        places_.remove(i);
        no_room_ = {};
        changed = true;
    }
    wanted_ = false;
    for (run::Place& place : places_) {
        if (!place.shared) continue;
        const Guest& he = *std::find_if(guests.begin(), guests.end(), [&](const Guest& g) { return g.peer == place.peer; });
        wanted_ |= he.in_world && (he.life == Life::Waiting || he.life == Life::Arriving);
        bool& used = turn_used_[place.peer];
        used |= he.life == Life::Arriving || he.life == Life::Alive || he.life == Life::Dead;
        if (!used || !he.in_world || he.life != Life::Waiting || port.tube_busy()) continue;
        used = false;
        place.from = take_turn(host_time);
        changed = true;
    }
    for (const Guest& guest : guests) {
        bool& no_room = no_room_[guest.peer];
        if (find_place(places_, guest.peer) || (no_room && !guest.in_world)) continue;
        run::Place place;
        place.peer = guest.peer;
        place.exit = anchor_;
        place.shared = true;
        for (int i = 0; i < spot_count_ && place.shared && !no_room; i++) {
            const Pose& spot = spots_[size_t(i)];
            if (!free(spot.p, 1, &run::Place::exit) && !COOP_MUT("two_in_one_tube")) continue;
            if (!port.room_for_tube(spot, anchor_)) continue;
            place.exit = spot;
            place.shared = false;
        }
        if (place.shared) {
            no_room = true;
            if (!guest.in_world || (awaited && !COOP_MUT("comes_into_a_birth")) || (port.tube_busy() && !COOP_MUT("comes_with_an_enemy"))) continue;
            turn_used_[guest.peer] = false;
            place.from = take_turn(host_time);
            place.back = beside_the_tube(port);
        }
        places_.add(place);
        changed = true;
    }
    return changed;
}

}  // namespace coop::scene
