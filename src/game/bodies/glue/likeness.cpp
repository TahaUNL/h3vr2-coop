// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong/PlayerMirrorBody.hpp"
#include "gen/Footlong/PlayerMirrorBody_Orientation.hpp"
#include "gen/Footlong/SosigDamageRenderer.hpp"
#include "gen/Footlong/SosigSkeleton.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/RenderTexture.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "il2/il2.hpp"

#include "game/bodies/glue/likeness.hpp"

#include <algorithm>
#include <array>
#include <cmath>

#include "base/mutation.hpp"

namespace coop::bodies::glue {

namespace {

/// A wound goes to the game as a place in the world. But a page of the menu that is shut is flat, and grows only a moment after it was turned to; the menu as a whole grows
/// from nothing and shrinks to nothing. Then all of the figure is one and the same place, or too small to tell two of them apart. While this lives everything above the figure
/// has its full size, and after that the one that it had: nobody sees it, for nothing is drawn meanwhile.
class Unfolded {
public:
    explicit Unfolded(::game::Transform* figure) {
        constexpr float kLargeEnough = 0.05f;  // in the open menu it is a tenth of a person
        const Vec3 size = il2::fast::lossy_scale(figure);
        if (std::min({std::fabs(size.x), std::fabs(size.y), std::fabs(size.z)}) > kLargeEnough || COOP_MUT("a_shut_page_is_flat")) return;
        for (::game::Transform* t = il2::fast::parent(figure); t && count_ < were_.size(); t = il2::fast::parent(t))
            if (const Vec3 scale = il2::fast::local_scale(t); !(scale == kOne)) {
                were_[count_++] = {t, scale};
                il2::fast::set_local_scale(t, kOne);
            }
    }
    ~Unfolded() {
        while (count_ > 0) count_--, il2::fast::set_local_scale(were_[count_].of, were_[count_].scale);
    }
    Unfolded(const Unfolded&) = delete;
    Unfolded& operator=(const Unfolded&) = delete;

private:
    static constexpr Vec3 kOne{1, 1, 1};
    struct Was {
        ::game::Transform* of = nullptr;  // for the length of one call: nothing of the game can go meanwhile
        Vec3 scale;
    };
    std::array<Was, 8> were_;
    size_t count_ = 0;
};

class GamesFigure final : public Likeness {
public:
    explicit GamesFigure(::game::PlayerMirrorBody* figure)
        : object_(figure->get_gameObject()), skin_(figure->damageRenderer().get()), bones_(figure->skeleton().get()), mirrored_(figure->orientation() == ::game::PlayerMirrorBody_Orientation::Mirror) {}

    bool seen() override {
        ::game::GameObject* object = object_.live();
        return object && il2::fast::active_in_hierarchy(object);
    }
    bool begun() override {
        ::game::SosigDamageRenderer* skin = skin_.live();
        return skin && skin->originalMesh().get() != nullptr;  // from its Awake
    }
    bool mirrored() const override { return mirrored_; }

    void wipe() override {
        ::game::SosigDamageRenderer* skin = skin_.live();
        // Nothing has been painted on it yet; and without its picture ResetDamage would wipe the screen.
        if (skin && skin->skinInit() && il2::alive(skin->damageMap().get())) skin->ResetDamage();
    }
    void paint(const puppet::Mark& mark, bool) override {
        ::game::SosigDamageRenderer* skin = skin_.live();
        ::game::Transform* bone = bones_.live() ? bones_->GetBone(mark.link) : nullptr;
        if (!skin || !object_.live() || !il2::alive(bone)) return;
        const Unfolded unfolded(object_->get_transform());
        const Vec3 at = bone->TransformPoint(mark.at);
        if (mark.line) skin->AddDamageLine(at, mark.radius, bone->TransformPoint(mark.to), mark.to_radius, mark.damage, mark.deform, 0);
        else skin->AddDamage(at, mark.radius, mark.damage, mark.deform, 0);
    }
    void bleed(const puppet::Mark&, float) override {}  // the game lets nothing run from them

private:
    il2::Handle<::game::GameObject> object_;
    il2::Handle<::game::SosigDamageRenderer> skin_;
    il2::Handle<::game::SosigSkeleton> bones_;
    bool mirrored_;
};

}  // namespace

std::unique_ptr<Likeness> likeness_of(::game::PlayerMirrorBody* figure) { return std::make_unique<GamesFigure>(figure); }

}  // namespace coop::bodies::glue
