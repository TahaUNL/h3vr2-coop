// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong.Content.Definitions/ProjectileImpactEffectDef.hpp"
#include "gen/Footlong/SimpleBlobShadow.hpp"
#include "gen/Footlong/SosigBody.hpp"
#include "gen/Footlong/SosigVFX.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Material.hpp"
#include "gen/UnityEngine.CoreModule/MaterialPropertyBlock.hpp"
#include "gen/UnityEngine.CoreModule/MeshRenderer.hpp"
#include "gen/UnityEngine.CoreModule/Renderer.hpp"
#include "gen/UnityEngine.CoreModule/Shader.hpp"
#include "gen/UnityEngine.CoreModule/Texture2D.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "il2/il2.hpp"

#include "game/bodies/glue/figures.hpp"

#include "base/mutation.hpp"

namespace coop::bodies::glue {

namespace {

/// From the inside to the outside: the shirt before the vest.
constexpr int kDressing[] = {local::kOutfit, local::kChest, local::kBelt, local::kHat, local::kFace, local::kEars, local::kBackpack};

constexpr Color kStone{0.55f, 0.57f, 0.6f, 1};

/// The way out of the body at this place of a link.
Vec3 outwards(Vec3 at) { return normalized(at - Vec3{0, clamp(at.y, -puppet::kLinkCore, puppet::kLinkCore), 0}); }

}  // namespace

std::unique_ptr<Figure> GameFigure::make(As as, rep::EntityId entity, Workshop& workshop, Feature& parts) {
    puppet::Spec spec;
    // What I leave behind is a player too until it falls. Then it is a corpse like all others.
    spec.role = as == As::Other || as == As::Fallen ? puppet::Role::Player : puppet::Role::Picture;
    spec.entity = as == As::Other ? entity : rep::kNoEntity;
    spec.own = as == As::Own;
    std::unique_ptr<puppet::Puppet> body = puppet::Puppet::make(spec);
    if (!body) return nullptr;
    std::unique_ptr<GameFigure> made(new GameFigure(std::move(body), parts));
    if (as == As::Other || as == As::Image) made->hands_.emplace(workshop, parts);
    return made;
}

bool GameFigure::step() {
    if (!body_->step() || (hands_ && !hands_->step())) return false;
    if (pale_) colour();  // also what he has just put on
    return true;
}

bool GameFigure::gone() const { return body_->gone() || (hands_ && hands_->gone()); }

void GameFigure::dress(const Outfit& outfit) {
    clothes_.clear();
    for (int slot : kDressing)
        if (outfit[size_t(slot)] != local::kNothing) clothes_.push_back(outfit[size_t(slot)]);
    body_->dress(clothes_);
    if (hands_) hands_->wear(outfit[local::kLeftGlove], outfit[local::kRightGlove]);
}

void GameFigure::show(bool visible) {
    if (visible == visible_) return;
    visible_ = visible;
    body_->show(visible);
    if (hands_) hands_->show(visible);
    if (!visible) return dry();
    if (late_) body_->set_links(links_, true);  // a hidden one has no skin yet, and the scripts have run
    if (pale_) colour();                        // SosigSkinner.OnEnable takes it away
}

void GameFigure::pose(const puppet::Links& links, const Pose (&wrists)[local::kHands], const local::Fingers (&fingers)[local::kHands], bool late) {
    links_ = links;
    late_ = late;
    body_->set_links(links, late && !COOP_MUT("my_body_swims_behind"));
    if (hands_) hands_->pose(wrists, fingers);
}

// ---- how it looks

void GameFigure::solid(bool on) { body_->let_touch(on || COOP_MUT("the_tube_is_no_shelter")); }

void GameFigure::pale(bool on) {
    if (on == pale_) return;
    pale_ = on;
    colour();
}

/// Without its own picture everything looks like stone. On the headset the game writes what it changes into the
/// materials, so the blocks of the renderers are free.
void GameFigure::colour() {
    static const i32 kColour = ::game::Shader::PropertyToID("_BaseColor"), kPicture = ::game::Shader::PropertyToID("_BaseMap");
    ::game::MaterialPropertyBlock* stone = nullptr;
    if (pale_) {
        stone = ::game::MaterialPropertyBlock::New();
        stone->SetTexture(kPicture, ::game::Texture2D::get_whiteTexture());
    }
    const auto paint = [&](::game::Renderer* r) {
        ::game::Material* material = stone ? r->get_sharedMaterial() : nullptr;
        if (stone) {
            if (!il2::alive(material) || !material->HasProperty(kColour)) return;
            Color c = kStone;
            c.a = material->GetColor(kColour).a;  // it is no opacity: that of a sosig has 0
            stone->SetColor(kColour, c);
        }
        r->SetPropertyBlock(stone);
    };
    guard(parts_, "colour of a figure", [&] {
        auto* disc = il2::get_component_in_children<::game::SimpleBlobShadow>(body_->object(), true);
        const ::game::Renderer* shadow = disc ? disc->shadow().get() : nullptr;  // no part of him
        const auto below = [&](il2::Object* top) {
            if (!il2::alive(top)) return;
            for (::game::MeshRenderer* r : *il2::get_components<::game::MeshRenderer>(top, il2::kChildren | il2::kInactiveToo))
                if (r != shadow) paint(r);
        };
        // His links stand beside his body, and what is hard of his clothes hangs on them.
        below(body_->object());
        for (int i = 0; i < puppet::kLinks; i++) below(body_->link_transform(i));
        if (hands_) hands_->each_skin(paint);
    });
}

void GameFigure::wipe() {
    body_->wipe();
    dry();
}

void GameFigure::dry() {
    if (!COOP_MUT("mustard_out_of_the_air")) body_->bleed(puppet::kTorso, {}, {0, 0, 1}, 0);
}

void GameFigure::paint(const puppet::Mark& mark, bool happens_now) {
    body_->paint(mark);
    if (happens_now && visible_) guard(parts_, "splash", [&] { splash(mark); });
}

/// As SosigLink.TakeHitDamage does it for a bullet that goes in, and BluntHit for a blow.
void GameFigure::splash(const puppet::Mark& mark) {
    const std::optional<float> strong = puppet::flying_from(mark);
    if (!strong) return;
    ::game::Transform* link = body_->link_transform(mark.link);
    ::game::SosigBody* body = body_->body();
    if (!il2::alive(link) || !il2::alive(body)) return;
    ::game::SosigVFX* effects = body->get_VFX();
    ::game::ProjectileImpactEffectDef* hits = il2::alive(effects) ? effects->get_Damage() : nullptr;
    if (!il2::alive(hits) || !hits->_loadRequestDirectTiny()) return;  // nobody has asked for them yet
    ::game::GameObject* prefab = hits->GetPrefabDirect(*strong);
    if (!il2::alive(prefab)) return;
    const Pose at = il2::fast::pose(link);
    ::game::UnityObject::Instantiate(static_cast<::game::UnityObject*>(prefab), at.point(mark.at), look_rotation(at.q * outwards(mark.at)));
}

void GameFigure::bleed(const puppet::Mark& mark, float rate) {
    if (visible_ || COOP_MUT("mustard_out_of_the_air")) body_->bleed(mark.link, mark.at, outwards(mark.at), rate);
}

// ---- its end

void GameFigure::fall(const puppet::Motions& motions, float tall) {
    hands_.reset();
    solid(true);
    body_->limp(motions, puppet::joints_of_a_corpse(tall));
}

void GameFigure::burst(int link, float force) { body_->explode_link(link, force); }
void GameFigure::sever(int link) { body_->sever(link); }
std::span<const puppet::Hit> GameFigure::hits() const { return puppet::Hits::on(*body_); }

}  // namespace coop::bodies::glue
