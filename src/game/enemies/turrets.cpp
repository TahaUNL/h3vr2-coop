#include "game/enemies/turrets.hpp"

#include <algorithm>

#include "base/mutation.hpp"

namespace coop::enemies {

bool TurretsHost::changed(const TurretNow& t) const {
    // Not when it was said to another entity: the world feature was switched off for a while and has made it anew.
    const auto it = sent_.find(t.key);
    const bool said = it != sent_.end() && it->second.entity != rep::kNoEntity && (it->second.entity == t.entity || COOP_MUT("what_was_said_is_known"));
    const TurretAim before = said ? it->second.aim : TurretAim{};
    const TurretAim& now = t.aim;
    const bool same_target = now.at == before.at && now.player == before.player && now.enemy == before.enemy;
    // While it sees its target every machine knows better where that is. When it has lost it the place stays.
    const bool same_place = now.at == TurretAim::At::Nobody || now.sees || distance_sq(now.last_seen, before.last_seen) < 0.01f;
    const bool same_rest = now.rest == before.rest || COOP_MUT("each_stops_where_it_is") || (COOP_MUT("nobody_hears_that_it_moves") && !now.rest);
    return !same_target || !same_place || !same_rest || now.sees != before.sees || now.shocked != before.shocked || now.chaffed != before.chaffed;
}

/// One without power is put wherever the host's stands. One that has power here is only turned in its box: if the host's stands
/// up without any, one of the two machines has not heard yet what the other one knows.
bool TurretOrder::may_put(TurretState here) const {
    if (here == TurretState::InItsBox) return (!aim.rest->raised && aim.rest->lift == 0) || COOP_MUT("comes_out_of_its_box");
    return here == TurretState::NoPower || COOP_MUT("pushes_against_the_game");
}

bool TurretsClient::read(TurretKey key, Bytes bytes, double now) {
    TurretAim aim;
    if (!unpack(bytes, aim)) return false;
    orders_[key] = {aim, now};
    return true;
}

const TurretOrder* TurretsClient::order(TurretKey key) const {
    const auto it = orders_.find(key);
    return it == orders_.end() ? nullptr : &it->second;
}

AiBody* AimPoints::at(rep::EntityId enemy, const Pose& head, double now) {
    auto it = std::ranges::find(points_, enemy, &One::enemy);
    if (it == points_.end()) {
        std::unique_ptr<AiBody> body = world_.make_aim_point(head);
        if (!body) return nullptr;
        points_.push_back({enemy, std::move(body), now});
        return points_.back().body.get();
    }
    it->asked = now;
    if (finite(head)) it->body->move(head, false);  // nobody looks around for it
    return it->body.get();
}

void AimPoints::update(double now) {
    retired_.update();
    std::erase_if(points_, [&](One& one) {
        if (now - one.asked < 1) return false;
        retired_.add(std::move(one.body));
        return true;
    });
}

void AimPoints::scene_leaving() {
    for (One& one : points_) retired_.add(std::move(one.body));
    points_.clear();
    retired_.clear();
}

}  // namespace coop::enemies
