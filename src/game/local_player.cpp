// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong.Content.Definitions/CommonStatusEffects.hpp"
#include "gen/Footlong.Content.Definitions/ItemDef.hpp"
#include "gen/Footlong.Content.Definitions/ItemWearableDef.hpp"
#include "gen/Footlong.Content.Definitions/StatusEffectDef.hpp"
#include "gen/Footlong/Gloves.hpp"
#include "gen/Footlong/HandAnimator.hpp"
#include "gen/Footlong/IStorage_ObjectStorage.hpp"
#include "gen/Footlong/InteractionHand.hpp"
#include "gen/Footlong/PauseMenu.hpp"
#include "gen/Footlong/Player.hpp"
#include "gen/Footlong/PlayerHitbox.hpp"
#include "gen/Footlong/Player_InherentPockets.hpp"
#include "gen/Footlong/Player_WearableSlots.hpp"
#include "gen/Footlong/Pocket.hpp"
#include "gen/Footlong/RaycastCharacterController.hpp"
#include "gen/Footlong/Settings.hpp"
#include "gen/Footlong/SettingsSO_Setting.hpp"
#include "gen/Footlong/Singleton_1.hpp"
#include "gen/Footlong/StatusEffect.hpp"
#include "gen/Footlong/StatusEffectCollection.hpp"
#include "gen/Footlong/Storable.hpp"
#include "gen/Footlong/Wearable.hpp"
#include "gen/Footlong/WearableSlot.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "il2/il2.hpp"

#include "game/local_player.hpp"

#include <cmath>

#include "base/mutation.hpp"
#include "game/content.hpp"
#include "game/puppet/measured.hpp"
#include "game/puppet/torso.hpp"
#include "mod/module.hpp"

namespace coop::local {

namespace {

using il2::Handle;
using ::game::Transform;

constexpr int kWristBone = 1, kBones = 26;  // of a glove: Gloves.GetBone()

/// The bones of the glove that a hand shows. The game puts another one there whenever my player changes his gloves.
struct Bones {
    Handle<::game::Gloves> glove;
    Handle<Transform> wrist;
    std::array<Handle<Transform>, kFingerJoints> joints;
};

/// The objects of the rig that stands in this scene, by the names of the game.
struct Rig {
    Handle<::game::Player> player;
    Handle<Transform> root, playspace, head, torso, shoulder;
    std::array<Handle<Transform>, kHands> controller, hit;  // `hit`: PlayerHitbox of the hand
    std::array<Handle<::game::InteractionHand>, kHands> hand;
    std::array<Bones, kHands> bones;
    std::array<Handle<::game::WearableSlot>, kWornSlots> slots;
    std::array<Handle<Transform>, kWornSlots> slot_places;
    Handle<::game::GameObject> menu;
    Handle<::game::SettingsSO_Setting> height;
};

class LocalPlayer final : public mod::Module {
public:
    /// Awake always: it only reads, and he can calibrate his height only once, when he presses "Continue".
    LocalPlayer() : Module("local player") { feature = always_awake("local player"); }
    ~LocalPlayer() override;

    void scene_ready() override;
    void scene_leaving() override;
    void late(const mod::Frame&) override;

    Player me;
    Rig rig;

private:
    float room() const { return puppet::yaw_of(il2::fast::rotation(rig.playspace)); }
    void read_hand(int hand, bool fingers);
    void read_clothes();
    void read_powers();
    ItemIndex worn_in(int slot);

    /// A hand or a slot that makes trouble does not take the rest of him along: he would be gone for everybody.
    Feature parts_ = always_awake("local player", -1);
    std::array<Handle<::game::ItemWearableDef>, kWornSlots> worn_;  // what `worn_index_` was looked up for
    std::array<ItemIndex, kWornSlots> worn_index_ = Player::no_clothes();
    Handle<::game::StatusEffectDef> ghost_, quad_damage_;
    puppet::Torso torso_;
    float torso_speed_ = 0;  // of the way to where he faces, per second
    puppet::Measured measured_;  // outlasts the scenes: the start screen is one of its own
    u32 rigs_ = 0;
};

LocalPlayer* g_module = nullptr;

LocalPlayer::~LocalPlayer() { g_module = nullptr; }

void LocalPlayer::scene_ready() {
    ::game::Player* p = ::game::Player::_instance();
    if (!il2::alive(p)) il2::fail("a scene without a player was called ready");
    rig = {};
    me = {};
    me.rig = ++rigs_;
    rig.root = p->get_transform();
    rig.playspace = p->_transPlayspace();
    rig.head = p->_transHead();
    rig.torso = p->_transTorso();
    rig.controller = {Handle<Transform>(p->_transHandLeft()), Handle<Transform>(p->_transHandRight())};
    rig.hand = {Handle<::game::InteractionHand>(p->_interactionHandLeft()), Handle<::game::InteractionHand>(p->_interactionHandRight())};
    ::game::PlayerHitbox* const shapes[] = {p->_hitboxHandLeft(), p->_hitboxHandRight()};
    for (int h = 0; h < kHands; h++)
        if (il2::alive(shapes[h])) rig.hit[size_t(h)] = shapes[h]->get_transform();
    if (::game::Player_WearableSlots* s = p->wearableSlots()) {
        // In the order of Worn.
        ::game::WearableSlot* const slots[kWornSlots] = {s->head(), s->face(), s->ears(), s->outfit(), s->chest(), s->belt(), s->backpack(), s->gloveLeft(), s->gloveRight()};
        for (size_t i = 0; i < rig.slots.size(); i++) {
            if (!il2::alive(slots[i])) continue;
            rig.slots[i] = slots[i];
            rig.slot_places[i] = slots[i]->get_transform();
        }
    }
    if (::game::Player_InherentPockets* pockets = p->pockets(); pockets && il2::alive(pockets->rifleSling().get())) rig.shoulder = pockets->rifleSling()->get_transform();
    if (::game::PauseMenu* menu = p->PauseMenu(); il2::alive(menu)) rig.menu = menu->get_gameObject();
    guard(parts_, "height", [&] {
        if (::game::Settings* all = ::game::Singleton_1<::game::Settings*>::_instance(); il2::alive(all)) rig.height = all->GetSetting("calibratedHeight");
    });
    torso_.start(puppet::yaw_of(il2::fast::rotation(rig.torso)), room());
    torso_speed_ = p->_torsoRotationSpeed();
    rig.player = p;  // last: without it nothing of him is read
}

void LocalPlayer::scene_leaving() {
    rig = {};
    me = {};
    me.rig = rigs_;
}

void LocalPlayer::late(const mod::Frame& frame) {
    me.there = false;
    ::game::Player* p = rig.player.live();
    if (!p) return;

    me.eyes = il2::fast::pose(rig.head);
    me.feet = il2::fast::position(rig.root);
    me.room_floor = il2::fast::position(rig.playspace).y;
    me.yaw = torso_.follow(me.eyes.q, room(), torso_speed_ > 0 ? torso_speed_ * frame.dt : 1);
    me.alive = !p->_isDead();
    me.resetting = p->IsResetting_backing();
    me.health = p->_currentHealth();
    me.most_health = p->_maxHealth();
    me.in_menu = rig.menu.live() && il2::fast::active_in_hierarchy(rig.menu);
    if (::game::RaycastCharacterController* legs = p->_characterController(); il2::alive(legs)) {
        me.sits = legs->seatedMode();
        me.calibrated = legs->seatedCalibratedHeight();
        const float climbs_until = legs->isClimbing().resetTime;
        me.on_his_feet = legs->raysGrounded() && !(climbs_until > 0 && climbs_until > il2::fast::time());
    }
    // The controller hears of a new height at once, but not in the start screen, where the game takes it: there it is switched off.
    if (rig.height) me.nodded = measured_.follow(COOP_MUT("asks_who_is_switched_off") ? me.calibrated : rig.height->floatValue(), il2::fast::local_pose(rig.head), me.rig);
    const bool told = mod::app::role() != mod::app::Role::None;
    for (int h = 0; h < kHands; h++) guard(parts_, h == kLeft ? "left hand" : "right hand", [&] { read_hand(h, told); });
    guard(parts_, "clothes", [&] { read_clothes(); });
    guard(parts_, "powerups", [&] { read_powers(); });
    me.there = true;
}

void LocalPlayer::read_hand(int h, bool fingers) {
    HandState& hand = me.hand[h];
    hand.fingers_known = false;
    if (Transform* shape = rig.hit[size_t(h)].live()) hand.palm = il2::fast::position(shape);
    ::game::InteractionHand* game_hand = rig.hand[size_t(h)].live();
    ::game::HandAnimator* animator = game_hand ? game_hand->animator().get() : nullptr;
    ::game::Gloves* glove = il2::alive(animator) ? animator->WearingGloves_backing().get() : nullptr;
    if (!il2::alive(glove)) {
        // For a moment, or in a scene that has not dressed him: better the controller than nothing.
        if (Transform* controller = rig.controller[size_t(h)].live()) hand.wrist = il2::fast::pose(controller);
        return;
    }
    Bones& bones = rig.bones[size_t(h)];
    if (bones.glove.get() != glove) {
        auto* all = h == kLeft ? glove->leftHandBones().get() : glove->rightHandBones().get();
        if (!all || all->size() < kBones) il2::fail("a glove with %d bones", all ? all->size() : 0);
        bones = {};
        bones.wrist = (*all)[kWristBone];
        for (size_t i = 0; i < kFingerJoints; i++) bones.joints[i] = (*all)[kFingerBones[i]];
        bones.glove = glove;
    }
    hand.wrist = il2::fast::pose(bones.wrist);
    if (!fingers) return;
    for (size_t i = 0; i < kFingerJoints; i++) hand.fingers[i] = il2::fast::local_rotation(bones.joints[i]);
    hand.fingers_known = true;
}

ItemIndex LocalPlayer::worn_in(int slot) {
    ::game::WearableSlot* place = rig.slots[size_t(slot)].live();
    ::game::Storable* stored = place ? place->storage().storable.get() : nullptr;
    ::game::Wearable* worn = il2::alive(stored) ? stored->wearable_backing().get() : nullptr;
    ::game::ItemWearableDef* definition = il2::alive(worn) ? worn->Def_backing().get() : nullptr;
    if (!definition) return kNothing;
    if (worn_[size_t(slot)].get() != definition) {
        if (!content::ready()) return kNothing;
        worn_index_[size_t(slot)] = content::number_here(definition->Item_backing());
        worn_[size_t(slot)] = definition;
    }
    return worn_index_[size_t(slot)];
}

void LocalPlayer::read_clothes() {
    for (int i = 0; i < kWornSlots; i++) {
        const ItemIndex it = worn_in(i);
        const bool told = int(it) < content::count();
        me.worn[size_t(i)] = told ? it : kNothing;
        me.only_here[size_t(i)] = told ? kNothing : it;
    }
    // GloveSwitcher.UpdateGlovesFromSlot: what lies in one slot is on both hands, unless there is another one.
    ItemIndex &left = me.worn[kLeftGlove], &right = me.worn[kRightGlove];
    if (left == kNothing && !COOP_MUT("one_glove_one_hand")) left = right;
    if (right == kNothing && !COOP_MUT("one_glove_one_hand")) right = left;
}

void LocalPlayer::read_powers() {
    me.ghost = me.quad_damage = false;
    ::game::StatusEffectCollection* effects = rig.player->_statusEffectCollection();
    auto* list = effects ? effects->_statusEffects().get() : nullptr;
    if (!list || list->size() == 0) return;  // as good as always
    if (!ghost_) ghost_ = ::game::CommonStatusEffects::get_Ghost();
    if (!quad_damage_) quad_damage_ = ::game::CommonStatusEffects::get_QuadDamage();
    for (::game::StatusEffect* effect : *list) {
        const ::game::StatusEffectDef* kind = effect ? effect->Def_backing().get() : nullptr;
        if (!kind) continue;
        me.ghost |= kind == ghost_.get();
        me.quad_damage |= kind == quad_damage_.get();
    }
}

}  // namespace

const Player& player() {
    static const Player nobody;
    return g_module ? g_module->me : nobody;
}

::game::Player* rig() { return g_module && g_module->me.there ? g_module->rig.player.live() : nullptr; }

::game::InteractionHand* hand(Hand h) { return rig() && (h == kLeft || h == kRight) ? g_module->rig.hand[size_t(h)].live() : nullptr; }

Pose slot_pose(int slot) {
    if (!rig() || slot < 0 || slot > kShoulder) return {};
    const Rig& r = g_module->rig;
    Transform* place = slot == kShoulder ? r.shoulder.live() : r.slot_places[size_t(slot)].live();
    return place ? il2::fast::pose(place) : Pose{};
}

std::unique_ptr<mod::Module> make_module() {
    auto module = std::make_unique<LocalPlayer>();
    g_module = module.get();
    return module;
}

}  // namespace coop::local
