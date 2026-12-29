#include "gen/Footlong/Audio.hpp"
#include "gen/Footlong/IPlayingSound.hpp"
#include "gen/Footlong/SosigBody.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.ParticleSystemModule/ParticleSystem.hpp"
#include "gen/UnityEngine.ParticleSystemModule/ParticleSystem_EmissionModule.hpp"
#include "gen/UnityEngine.ParticleSystemModule/ParticleSystem_MainModule.hpp"

#include "game/puppet/glue/common.hpp"

#include "game/puppet/glue/blood.hpp"

#include "base/mutation.hpp"
#include "game/sound/sound.hpp"

namespace coop::puppet::glue {

void Blood::flow(::game::SosigBody* body, ::game::Transform* link, Vec3 at, Vec3 direction, float rate, bool heard) {
    law_ = {};
    law_.add(rate);
    if (!law_.runs()) return stop(body);
    // Null: the player wants to see no gore.
    ::game::ParticleSystem* effect = body->bleedFX();
    if (il2::alive(effect) && il2::alive(link)) {
        // SosigBody.AddBleeding.
        const Pose here = il2::fast::pose(link);
        ::game::Transform* t = effect->get_transform();
        il2::fast::set_pose(t, {here.point(at), look_rotation(normalized(here.q * direction, {0, 0, 1}))});
        if (!COOP_MUT("blood_out_of_the_air")) il2::fast::set_parent(t, link, true);
    }
    flows_ = true;
    heard_ = heard;
    shown_ = 0;
    show(body);
}

void Blood::tick(::game::SosigBody* body, float dt) {
    if (!flows_) return;
    if (!COOP_MUT("blood_never_dries")) law_.advance(dt);
    if (!law_.runs()) return stop(body);
    // It runs for half a minute and gets weaker: nobody sees steps of a twentieth.
    if (std::fabs(law_.emission() - shown_) > 0.05f * shown_) show(body);
}

void Blood::show(::game::SosigBody* body) {
    guard(g_effects, "blood", [&] {
        shown_ = law_.emission();
        ::game::ParticleSystem* effect = body->bleedFX();
        if (!il2::alive(effect)) return;
        if (!effect->get_isPlaying()) effect->Play();
        effect->get_emission().set_rateOverTimeMultiplier(law_.emission());
        effect->get_main().set_startSpeedMultiplier(law_.speed());
        if (sound_ || !heard_) return;
        const sound::Quiet everybody_has_it;
        if (auto* audio = standing<::game::Audio>()) sound_ = il2::Handle<::game::IPlayingSound>(audio->PlaySound(body->bleedSound(), effect->get_transform()));
    });
}

void Blood::stop(::game::SosigBody* body) {
    if (!flows_) return;
    flows_ = false;
    law_.stop();
    silence();
    guard(g_effects, "end of blood", [&] {
        ::game::ParticleSystem* effect = il2::alive(body) ? body->bleedFX().get() : nullptr;
        if (il2::alive(effect)) effect->Stop();
    });
}

void Blood::silence() {
    if (!sound_) return;
    try_to("stop the sound of blood", [&] { if (il2::ready()) sound_->Stop(); });
    sound_.reset();
}

}  // namespace coop::puppet::glue
