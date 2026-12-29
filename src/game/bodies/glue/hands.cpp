// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong/GloveSwitcher.hpp"
#include "gen/Footlong/Gloves.hpp"
#include "gen/Footlong/Player.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/MonoBehaviour.hpp"
#include "gen/UnityEngine.CoreModule/SkinnedMeshRenderer.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "il2/il2.hpp"

#include "game/bodies/glue/hands.hpp"

#include <string_view>

#include "base/mutation.hpp"

namespace coop::bodies::glue {

namespace fast = il2::fast;
using ::game::GameObject;
using ::game::Transform;

namespace {

/// The bones of every glove of the game, by their number in Gloves.GetBone().
constexpr std::string_view kBones[] = {
    "XRHand_Palm",           "XRHand_Wrist",
    "XRHand_ThumbMetacarpal", "XRHand_ThumbProximal", "XRHand_ThumbDistal",        "XRHand_ThumbTip",
    "XRHand_IndexMetacarpal", "XRHand_IndexProximal", "XRHand_IndexIntermediate",  "XRHand_IndexDistal",  "XRHand_IndexTip",
    "XRHand_MiddleMetacarpal", "XRHand_MiddleProximal", "XRHand_MiddleIntermediate", "XRHand_MiddleDistal", "XRHand_MiddleTip",
    "XRHand_RingMetacarpal",  "XRHand_RingProximal",  "XRHand_RingIntermediate",   "XRHand_RingDistal",   "XRHand_RingTip",
    "XRHand_LittleMetacarpal", "XRHand_LittleProximal", "XRHand_LittleIntermediate", "XRHand_LittleDistal", "XRHand_LittleTip"};
constexpr int kWrist = 1;

using BoneList = std::array<Transform*, std::size(kBones)>;

/// Finds the bones below `t` and destroys everything else there. The bare hands of my own player carry more than a hand
/// while he wears them: FollowHandBone hangs the finger tip that presses buttons and the place of the wrist menu on them.
void only_bones(Transform* t, BoneList& bones) {
    for (int i = fast::child_count(t); i-- > 0;) {
        Transform* child = fast::child(t, i);
        const std::string name = il2::name_of(child);
        const auto bone = std::find(std::begin(kBones), std::end(kBones), name);
        if (bone == std::end(kBones)) {
            if (!COOP_MUT("hands_carry_my_things")) il2::destroy_now(child->get_gameObject());
            continue;
        }
        bones[size_t(bone - std::begin(kBones))] = child;
        only_bones(child, bones);
    }
}

GameObject* hand_of(::game::Gloves* pair, int hand) {
    return (hand == local::kLeft) != COOP_MUT("hands_are_swapped") ? pair->leftHandRoot().get() : pair->rightHandRoot().get();
}

/// The bare hands of this scene. They belong to my player; when he wears a glove they wait, switched off, under his
/// GloveSwitcher, else they hang on his HandAnimators.
::game::Gloves* bare_hands() {
    ::game::Player* me = local::rig();
    auto* switcher = me ? il2::get_component_in_children<::game::GloveSwitcher>(me, true) : nullptr;
    ::game::Gloves* bare = switcher ? switcher->defaultGloves().get() : nullptr;
    if (!il2::alive(bare)) il2::fail("my player has no bare hands");
    return bare;
}

}  // namespace

void Hands::wear(local::ItemIndex left, local::ItemIndex right) {
    const local::ItemIndex wanted[] = {left, right};
    for (size_t h = 0; h < hands_.size(); h++) {
        One& hand = hands_[h];
        if (hand.wanted == wanted[h]) continue;
        hand.wanted = wanted[h];
        hand.settled = false;
        hand.coming = hand.wanted == local::kNothing ? content::Prefab() : content::Prefab(hand.wanted, content::Role::GloveWorn);
    }
}

bool Hands::step() {
    for (int h = 0; h < local::kHands; h++) {
        One& hand = hands_[size_t(h)];
        if (hand.settled) continue;
        if (!hand.coming.ready() && !hand.coming.failed()) return false;
        std::unique_ptr<Glove> made;
        if (hand.coming.ready()) {
            guard(parts_, "glove of a player", [&] {
                auto* pair = il2::get_component<::game::Gloves>(hand.coming.get());
                if (!pair) il2::fail("%s is no pair of gloves", il2::name_of(hand.coming.get()).c_str());
                made = make(h, hand_of(pair, h));
                made->pair = std::move(hand.coming);
            });
        }
        if (!made) guard(parts_, "hand of a player", [&] { made = make(h, hand_of(bare_hands(), h)); });
        hand.coming = {};
        hand.glove = std::move(made);
        hand.settled = true;
        if (hand.glove && !COOP_MUT("a_new_glove_hangs_at_zero")) put(*hand.glove, h);
        return hands_[0].settled && hands_[1].settled;
    }
    return true;
}

std::unique_ptr<Hands::Glove> Hands::make(int hand, GameObject* original) {
    auto glove = std::make_unique<Glove>();
    glove->root = workshop_.copy(original);
    Transform* root = glove->root->get_transform();
    BoneList bones{};
    for (int i = fast::child_count(root); i-- > 0;) {
        Transform* child = fast::child(root, i);
        if (il2::name_of(child) == kBones[kWrist]) {
            bones[kWrist] = child;
            only_bones(child, bones);
        } else if (auto* skin = il2::get_component<::game::SkinnedMeshRenderer>(child)) {
            glove->skin = skin;
        } else {
            il2::destroy_now(child->get_gameObject());
        }
    }
    for (::game::MonoBehaviour* script : *il2::get_components<::game::MonoBehaviour>(glove->root, il2::kChildren | il2::kInactiveToo)) il2::destroy_now(script);
    if (!bones[kWrist] || !glove->skin) il2::fail("%s is no hand", il2::name_of(original).c_str());
    glove->skin->set_enabled(true);
    glove->wrist = bones[kWrist];
    for (size_t i = 0; i < glove->joints.size(); i++) {
        Transform* joint = bones[size_t(local::kFingerBones[i])];
        if (!joint) il2::fail("%s has no bone %d", il2::name_of(original).c_str(), local::kFingerBones[i]);
        glove->joints[i] = joint;
    }
    glove->root->set_name(hand == local::kLeft ? "coop hand L" : "coop hand R");
    Workshop::let_out(glove->root);
    fast::set_active(glove->root, visible_);
    return glove;
}

bool Hands::gone() const {
    for (const One& hand : hands_)
        if (hand.glove && !hand.glove->root.live()) return true;
    return false;
}

void Hands::pose(const Pose (&wrists)[local::kHands], const local::Fingers (&fingers)[local::kHands]) {
    for (int h = 0; h < local::kHands; h++) {
        wrists_[h] = wrists[h];
        fingers_[h] = fingers[h];
        if (Glove* glove = hands_[size_t(h)].glove.get()) put(*glove, h);
    }
}

void Hands::put(Glove& glove, int h) {
    static const local::Fingers nobody_has_said{};
    fast::set_pose(glove.wrist, wrists_[h]);
    if (fingers_[h] == nobody_has_said) return;
    for (size_t i = 0; i < glove.joints.size(); i++) {
        if (glove.turned && glove.fingers[i] == fingers_[h][i]) continue;
        glove.fingers[i] = fingers_[h][i];
        fast::set_local_rotation(glove.joints[i], fingers_[h][i]);
    }
    glove.turned = true;
}

void Hands::show(bool visible) {
    if (visible == visible_) return;
    visible_ = visible;
    for (const One& hand : hands_)
        if (hand.glove) fast::set_active(hand.glove->root, visible);
}

}  // namespace coop::bodies::glue
