// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong/PlayerMirror.hpp"
#include "gen/Footlong/PlayerMirrorBody.hpp"
#include "gen/Footlong/SosigSkeleton.hpp"
#include "gen/Footlong/Volume.hpp"
#include "gen/Footlong/Volume_Shape.hpp"
#include "gen/UnityEngine.CoreModule/Bounds.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "il2/il2.hpp"

#include "game/bodies/glue/images.hpp"

#include <utility>

#include "base/mutation.hpp"
#include "game/bodies/glue/likeness.hpp"

namespace coop::bodies::glue {

const Mirror* Images::mirror() {
    // Between two scenes there is none, and that would be remembered for the next one.
    if (!local::rig() && !COOP_MUT("no_mirror_is_remembered")) return nullptr;
    if (!std::exchange(looked_for_mirror_, true)) {
        auto* all = il2::find_objects<::game::PlayerMirror>(true);
        ::game::PlayerMirror* found = all->size() ? (*all)[0] : nullptr;
        ::game::Volume* before_it = found ? found->volume().get() : nullptr;
        if (found && il2::alive(before_it) && il2::alive(found->sosig().get())) {
            if (before_it->shape() != ::game::Volume_Shape::Box) il2::fail("the mirror looks at something else than a box");
            // PlayerMirrorBody.UpdateHand turns the hands over at the space of its own object: that is the glass.
            mirror_.plane = il2::fast::pose(found->sosig()->get_transform());
            mirror_.box.at = il2::fast::pose(before_it->get_transform());
            const Vec3 size = il2::fast::lossy_scale(before_it->get_transform());
            mirror_.box.middle = scale(before_it->boxBounds().m_Center, size);
            mirror_.box.half = scale(before_it->boxBounds().m_Extents, size);
            object_ = found;
        }
    }
    ::game::PlayerMirror* found = object_.live();
    if (!found) return nullptr;
    mirror_.on = found->active();
    return &mirror_;
}

bool Images::reflected(int link, Pose& out) {
    ::game::PlayerMirror* found = object_.live();
    if (!found || !found->active() || !il2::alive(found->sosig().get())) return false;
    auto& bone = bones_[size_t(link)];
    if (!bone.live())
        if (::game::SosigSkeleton* skeleton = found->sosig()->skeleton(); il2::alive(skeleton)) bone = skeleton->GetBone(link);
    if (!bone.live()) return false;
    out = puppet::mirrored(mirror_.plane, il2::fast::pose(bone));
    return true;
}

void Images::follow(const local::Player& me) {
    ::game::PlayerMirror* found = object_.live();
    if (!found || !found->active() || !me.there || !il2::alive(found->sosig().get()) || COOP_MUT("hands_lag_behind_in_the_glass")) return;
    ::game::Transform* const hands[local::kHands] = {found->sosig()->leftHand(), found->sosig()->rightHand()};
    for (int h = 0; h < local::kHands; h++)  // my left hand is the right one of the figure
        if (il2::alive(hands[h]) && finite(me.hand[1 - h].wrist)) il2::fast::set_pose(hands[h], puppet::mirrored(mirror_.plane, me.hand[1 - h].wrist));
}

std::span<Likeness* const> Images::of_me() {
    const u32 rig = local::rig() ? local::player().rig : 0;
    if (rig != rig_) {
        rig_ = rig;
        mine_.clear(), listed_.clear();
        if (rig != 0)
            for (::game::PlayerMirrorBody* figure : *il2::find_objects<::game::PlayerMirrorBody>(true)) listed_.push_back(mine_.emplace_back(likeness_of(figure)).get());
    }
    return listed_;
}

}  // namespace coop::bodies::glue
