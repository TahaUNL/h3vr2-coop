// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/FMODUnity/EventInstance.layout.hpp"
#include "gen/FMODUnity/EventReference.hpp"
#include "gen/FMODUnity/RESULT.hpp"
#include "gen/Footlong.Content.Definitions/AudioStrength.hpp"
#include "gen/Footlong/AIManager_SpeechChannel.hpp"
#include "gen/Footlong/Audio.hpp"
#include "gen/Footlong/Audio_PlayingSound.hpp"
#include "gen/Footlong/EventTracker_EventType.hpp"
#include "gen/Footlong/Facility.hpp"
#include "gen/Footlong/IPlayingSound.hpp"
#include "gen/Footlong/ObjectImpacts.hpp"
#include "gen/Footlong/ReactiveButton.hpp"
#include "gen/Footlong/Sosig.hpp"
#include "gen/Footlong/SosigBrain.hpp"
#include "gen/Footlong/SosigExtruder.hpp"
#include "gen/Footlong/SosigExtruder_SosigOrder.hpp"
#include "gen/Footlong/SosigGrinder.hpp"
#include "gen/Footlong/SosigVoiceLine_Channel.hpp"
#include "gen/Footlong/SosigVoice_Line.hpp"
#include "gen/Footlong/SoundParams.hpp"
#include "gen/Footlong/TeleportHomeIfLeaveVolume.hpp"
#include "gen/Footlong/TippyTerminal.hpp"
#include "gen/Footlong/VendOSSlider.hpp"
#include "gen/Unity.Entities/Entity.layout.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.PhysicsModule/Collider.hpp"
#include "il2/il2.hpp"

#include "game/sound/glue/hooks.hpp"

#include <utility>

#include "base/mutation.hpp"
#include "game/enemies/enemies.hpp"
#include "game/sound/glue/origins.hpp"
#include "mod/module.hpp"

namespace coop::sound::glue {

namespace app = mod::app;
using il2::Flow;
using il2::Hook;

namespace {

bool alone() { return app::role() == app::Role::None; }

Object object_of(::game::Collider* c) { return il2::alive(c) ? number_of(c->get_transform()) : 0; }

}  // namespace

void Hooks::install() {
    install_sounds();
    install_callers();
    install_enemies();
}

// ---- every sound

void Hooks::install_sounds() {
    using PlaySound = Hook<::game::Audio::M::PlaySound_EventReference_SoundParams>;
    PlaySound::before(feature_, [this](::game::Audio*, ::game::EventReference& reference, ::game::SoundParams*& p, Flow<::game::IPlayingSound*>& flow) {
        follow_ = 0;  // the last one has thrown if this is still set
        if (alone() || !p) return;
        Made made = read(reference, p);
        made.sound.urgent = port_.urgent;
        if (made.object == 0 && port_.caller) made.object = kCaller;
        if (kept_) {
            core_.for_others(made);
            return flow.skip(nullptr);
        }
        const Answer answer = core_.asks(made);
        follow_ = answer.follow;
        if (!answer.play) flow.skip(nullptr);
    });
    PlaySound::after(feature_, [this](::game::Audio*, ::game::EventReference&, ::game::SoundParams*&, ::game::IPlayingSound*& sound, bool) {
        if (const u32 follow = std::exchange(follow_, 0)) core_.follows(follow, port_.voices.keep(sound));
    });

    Hook<::game::Audio_PlayingSound::M::Stop>::before(feature_, [this](::game::Audio_PlayingSound* sound) {
        if (const Voice v = port_.voices.find(sound)) core_.stopped(v);
    });
    // Where PlayingSound.SetParameterByName jumps to; that one is too short for a hook.
    Hook<::game::EventInstance::M::setParameterByName>::before(feature_, [this](::game::EventInstance* handle, il2::String*& name, float& value, bool&) {
        const Voice v = port_.voices.find(handle);
        if (v == 0) return;
        if (const int d = dial_of(name); d >= 0) core_.turned(v, Dial(d), value);
    });

    Hook<::game::ObjectImpacts::M::QueueObjectImpactSound>::before(
        feature_, [this](::game::AudioProfileObject_ImpactEvent*&, float&, ::game::AudioStrength&, Vec3& at, ::game::Collider*& thing, ::game::Collider*& other,
                         Flow<void>& flow) {
            if (!alone() && !core_.clashes(object_of(thing), object_of(other), at)) flow.skip();
        });
}

// ---- functions that give their sounds only a place

void Hooks::install_callers() {
    const auto speaks = [this](auto hook, auto whose) {
        using Speaks = decltype(hook);
        Speaks::before(feature_, [this, whose](auto* self, auto&... arguments) {
            port_.caller.reset();
            if (!alone() && !COOP_MUT("screens_stand_nowhere")) port_.caller = whose(self, arguments...);
        });
        Speaks::after(feature_, [this](auto&&...) { port_.caller.reset(); });
    };
    const auto itself = [](auto* self, auto&...) { return origins::of(self->get_transform()); };
    // On the screen of a machine, or in my own menu. What the click does comes inside of it.
    speaks(Hook<::game::ReactiveButton::M::OnPointerClick>{}, itself);
    speaks(Hook<::game::VendOSSlider::M::OnValueChanged>{}, itself);
    speaks(Hook<::game::TippyTerminal::M::LoadRoundInSelectedLoadable>{}, itself);
    speaks(Hook<::game::SosigExtruder::M::StartExtrudingSosig>{}, [](auto*, auto&...) { return origins::of_tube(); });
    // Box or scanner: it leaves its store, and the game puts it back to where it stood.
    using FliesHome = Hook<::game::TeleportHomeIfLeaveVolume::M::TeleportHome>;
    FliesHome::before(feature_, [this](::game::TeleportHomeIfLeaveVolume* way) {
        port_.flies_home.reset();
        if (!alone()) port_.flies_home = origins::of(way->get_transform());
    });
    FliesHome::after(feature_, [this](auto&&...) { port_.flies_home.reset(); });
    speaks(Hook<::game::SosigGrinder::M::GrindSosig>{}, [](auto*, ::game::Sosig*& victim, auto&...) { return origins::of_grinder(victim); });
}

// ---- what enemies mean to others than the host's player

namespace {
/// What he says by himself while he keeps watch. Everything else his body makes him say.
bool is_remark(::game::SosigVoice_Line line) {
    using Line = ::game::SosigVoice_Line;
    return line == Line::Guarding || line == Line::Wander || line == Line::Observing || line == Line::Scanned;
}
}  // namespace

void Hooks::give_back_voice() {
    if (::game::SosigBrain* brain = kept_.live()) {
        brain->speakingSound() = voice_.get();
        brain->speakingChannel() = channel_.get();
    }
    kept_.reset(), voice_.reset(), channel_.reset();
}

void Hooks::install_enemies() {
    using Says = Hook<::game::SosigBrain::M::Speak_Line>;
    Says::before(feature_, [this](::game::SosigBrain*, ::game::SosigVoice_Line& line, Flow<bool>&) { port_.cries = !is_remark(line) && !COOP_MUT("a_cry_is_a_remark"); });
    Says::after(feature_, [this](::game::SosigBrain*, ::game::SosigVoice_Line&, bool&, bool) { port_.cries = false; });

    // Every word of an enemy goes through this one.
    using SaysThis = Hook<::game::SosigBrain::M::Speak_EventReference_String_Channel_Boolean>;
    SaysThis::before(feature_, [this](::game::SosigBrain* brain, ::game::EventReference&, il2::String*&, ::game::SosigVoiceLine_Channel&, bool& urgent, Flow<bool>&) {
        port_.urgent = urgent;
        give_back_voice();  // the last one has thrown if there is still one
        // The host's is speaking with the host's player, and so he bears it in silence. For the others he says nothing at this moment, and they are to hear him: for as long as the
        // game decides about this cry it finds him silent. Not when what he is saying is a cry too, which is followed because all of them hear it.
        if (alone() || !port_.cries || urgent || !app::is_host() || !speaks(brain) || port_.voices.find(one_of(brain->speakingSound())) != 0 ||
            !origins::of_mouth(brain).person || COOP_MUT("he_cries_for_whom_he_speaks_with"))
            return;
        kept_ = brain;
        voice_ = brain->speakingSound();
        channel_ = brain->speakingChannel();
        brain->speakingSound() = nullptr;
    });
    SaysThis::after(feature_, [this](::game::SosigBrain*, ::game::EventReference&, il2::String*&, ::game::SosigVoiceLine_Channel&, bool&, bool&, bool) {
        port_.urgent = false;
        give_back_voice();
    });

    // The game asks for its own player only.
    Hook<::game::SosigBrain::M::IsInRangeForSpeech>::after(feature_, [this](::game::SosigBrain* brain, bool& near, bool) {
        if (!near && app::is_host() && !COOP_MUT("only_the_host_hears_them")) near = core_.in_earshot(il2::fast::position(brain->get_transform()));
    });
    Hook<::game::Facility::M::OnEventTracked>::before(
        feature_, [this](::game::Facility*, ::game::EventTracker_EventType& type, il2::Object*&, il2::Array<il2::Object*>*& data) {
            if (type != ::game::EventTracker_EventType::SosigEnterCombat || !app::is_host()) return;
            il2::Object* target = data && data->size() > 0 ? (*data)[0].get() : nullptr;
            if (!target || !il2::is<::game::Entity>(target)) return;
            const rep::PeerId p = enemies::player_of(il2::unbox<::game::Entity>(target));
            if (p != rep::kNoPeer && !COOP_MUT("music_for_the_host_alone")) core_.goes_for(p);
        });
}

}  // namespace coop::sound::glue
