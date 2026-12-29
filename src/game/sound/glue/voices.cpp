// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/FMODUnity/EventDescription.layout.hpp"
#include "gen/FMODUnity/EventInstance.layout.hpp"
#include "gen/FMODUnity/EventReference.hpp"
#include "gen/FMODUnity/RuntimeManager.hpp"
#include "gen/Footlong.Content.Definitions/AudioStrength.hpp"
#include "gen/Footlong.Content.Definitions/AudioSurfaceType.hpp"
#include "gen/Footlong/Audio.hpp"
#include "gen/Footlong/Audio_PlayingSound.hpp"
#include "gen/Footlong/SoundParams.hpp"
#include "gen/Footlong/SoundParamsObjectImpact.hpp"
#include "gen/Footlong/SoundState.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "il2/il2.hpp"

#include "game/sound/glue/voices.hpp"

#include <algorithm>
#include <cstring>

#include "base/mutation.hpp"

namespace coop::sound::glue {

namespace {

using PlaySound = il2::Hook<::game::Audio::M::PlaySound_EventReference_SoundParams>;
using Value = il2::ValueTuple<il2::String*, float>;

static_assert(sizeof(Event::id) == sizeof(::game::EventReference));

::game::EventReference reference_to(const Event& e) {
    ::game::EventReference reference;
    std::memcpy(&reference, e.id.data(), sizeof reference);
    return reference;
}

/// Null between two scenes. The property of the class would search the whole scene then.
::game::Audio* audio() {
    ::game::Audio* one = ::game::Audio::_instance();
    return il2::alive(one) ? one : nullptr;
}

/// The names as strings of the game, once for all.
il2::String* name_for_the_game(Dial d) {
    static std::array<il2::Handle<il2::String>, size_t(kDials)> names;
    il2::Handle<il2::String>& name = names[size_t(d)];
    if (!name.get()) name = il2::new_string(std::string_view(name_of(d)));
    return name;
}

bool same(const il2::String* a, const char* b) {
    if (!a) return false;
    const std::u16string_view text = a->view();
    size_t i = 0;
    while (i < text.size() && b[i] != 0 && text[i] == char16_t(b[i])) i++;
    return i == text.size() && b[i] == 0;
}

/// One value more, or another one for a name that is there.
void set_value(::game::SoundParams* p, Dial d, float value) {
    il2::Array<Value>* before = p->ExtraParameters();
    const int n = before ? before->size() : 0;
    for (int i = 0; i < n; i++)
        if (same((*before)[i].Item1, name_of(d))) {
            (*before)[i].Item2 = value;
            return;
        }
    auto* all = il2::new_array<Value>(n + 1);
    for (int i = 0; i < n; i++) (*all)[i] = (*before)[i];
    (*all)[n].Item1 = name_for_the_game(d);
    (*all)[n].Item2 = value;
    p->ExtraParameters() = all;
}

}  // namespace

Event event_of(const ::game::EventReference& reference) {
    Event e;
    std::memcpy(e.id.data(), &reference, sizeof reference);
    return e;
}

int dial_of(const il2::String* name) {
    for (int d = 0; d < kDials; d++)
        if (same(name, name_of(Dial(d)))) return d;
    return -1;
}

Made read(const ::game::EventReference& reference, ::game::SoundParams* p) {
    Made made;
    Sound& s = made.sound;
    s.event = event_of(reference);
    ::game::Transform* from = p->Transform();
    if (il2::alive(from)) {
        made.object = number_of(from);
        s.at = il2::fast::position(from);
    } else {
        s.at = p->WorldPos();
    }
    s.muffled = p->OccludeFromPlayer();
    if (il2::Array<Value>* values = p->ExtraParameters())
        for (Value& v : *values)
            if (const int d = dial_of(v.Item1); d >= 0) s.dials.set(Dial(d), v.Item2);
    if (il2::Object* data = p->UserData(); data && il2::is<il2::String>(data)) s.line = il2::to_utf8(static_cast<il2::String*>(data));
    if (auto* impact = il2::try_cast<::game::SoundParamsObjectImpact>(p)) {
        s.clash = true;
        s.impact.intensity = impact->Intensity();
        s.impact.strength = u8(impact->Strength());
        s.impact.surface = i8(impact->SurfaceType());
    }
    return made;
}

::game::Audio_PlayingSound* one_of(::game::IPlayingSound* sound) {
    return il2::try_cast<::game::Audio_PlayingSound>(reinterpret_cast<il2::Object*>(sound));
}

namespace {

::game::GameObject* object_of(::game::Audio_PlayingSound* sound) {
    ::game::SoundParams* p = sound->Params();
    ::game::Transform* from = p ? p->Transform().get() : nullptr;
    return il2::alive(from) ? from->get_gameObject() : nullptr;
}

}  // namespace

// ---- kept

Voice Voices::add(::game::Audio_PlayingSound* sound, ::game::GameObject* object) {
    if (!sound) return 0;
    Kept& k = kept_.emplace_back();
    k.voice = ++last_;
    k.sound = sound;
    k.object = object;
    return k.voice;
}

Voice Voices::keep(::game::IPlayingSound* sound) {
    ::game::Audio_PlayingSound* one = one_of(sound);
    return one ? add(one, object_of(one)) : 0;
}

void Voices::running(const Table& table, std::vector<std::pair<Made, Voice>>& out) {
    ::game::Audio* player = audio();
    if (!player || COOP_MUT("nobody_looks_what_goes_on")) return;
    const auto look_at = [&](::game::Audio_PlayingSound* sound) {
        if (!sound || !sound->Params() || sound->State_backing() == ::game::SoundState::Finished) return;
        const int row = table.find(event_of(sound->FmodEventReference()));
        if (row < 0 || !table[row].held || find(sound) != 0) return;
        out.emplace_back(read(sound->FmodEventReference(), sound->Params()), add(sound, object_of(sound)));
    };
    // The game never takes one out of the first list, so most of them have ended long ago.
    if (auto* begun = player->_soundsLookup().get())
        for (auto [handle, sound] : *begun) look_at(sound);
    if (auto* waiting = player->_deferredSounds().get())
        for (::game::Audio_PlayingSound* sound : *waiting) look_at(sound);
}

const Voices::Kept* Voices::at(Voice v) const {
    const auto k = std::find_if(kept_.begin(), kept_.end(), [&](const Kept& x) { return x.voice == v; });
    return k != kept_.end() && v != 0 ? &*k : nullptr;
}

Voice Voices::find(const ::game::Audio_PlayingSound* sound) const {
    for (const Kept& k : kept_)
        if (k.sound.get() == sound) return k.voice;
    return 0;
}

Voice Voices::find(const ::game::EventInstance* handle) const {
    for (const Kept& k : kept_)
        if (&k.sound->FmodEventInstance() == handle) return k.voice;
    return 0;
}

void Voices::forget(Voice v) {
    if (const Kept* k = at(v)) kept_.erase(kept_.begin() + (k - kept_.data()));
}

Life Voices::life(Voice v) const {
    const Kept* k = at(v);
    if (!k || k->sound->State_backing() == ::game::SoundState::Finished) return Life::Over;
    if (!k->object.get() || COOP_MUT("nobody_asks_whether_it_sleeps")) return Life::Sounds;
    return k->object.live() && il2::fast::active_in_hierarchy(k->object) ? Life::Sounds : Life::Stranded;
}

void Voices::turn(Voice v, Dial d, float value) {
    const Kept* k = at(v);
    if (!k) return;
    // One that waits for its sound to arrive has nothing at FMOD yet that a value could be given to.
    if (k->sound->State_backing() == ::game::SoundState::Deferred && !COOP_MUT("turns_get_lost_on_the_way")) set_value(k->sound->Params(), d, value);
    else k->sound->SetParameterByName(name_for_the_game(d), value);
}

void Voices::stop(Voice v) {
    const Kept* k = at(v);
    if (!k) return;
    // Stop() of one that waits asks for Audio.I. When that is gone, so is the list in which it waits.
    if (k->sound->State_backing() == ::game::SoundState::Deferred && !audio()) return;
    k->sound->Stop();
}

// ---- playing

bool Voices::known(const Event& event) {
    ::game::EventDescription description{};
    return ::game::RuntimeManager::TryGetEventDescription(reference_to(event), description);
}

::game::IPlayingSound* Voices::begin(const Sound& s, ::game::Transform* from, Vec3 at) {
    ::game::Audio* player = audio();
    if (!player) return nullptr;
    ::game::SoundParams* p = nullptr;
    if (s.clash && !COOP_MUT("collisions_are_plain_sounds")) {
        auto* impact = ::game::SoundParamsObjectImpact::New();
        impact->Intensity() = s.impact.intensity;
        impact->Strength() = ::game::AudioStrength(s.impact.strength);
        impact->SurfaceType() = ::game::AudioSurfaceType(s.impact.surface);
        p = impact;
    } else {
        p = ::game::SoundParams::New();
    }
    p->Transform() = from;
    p->WorldPos() = at;
    p->OccludeFromPlayer() = s.muffled;
    if (s.dials.any()) {
        int n = 0;
        for (int d = 0; d < kDials; d++) n += s.dials.has(Dial(d));
        auto* values = il2::new_array<Value>(n);
        n = 0;
        for (int d = 0; d < kDials; d++) {
            if (!s.dials.has(Dial(d))) continue;
            (*values)[n].Item1 = name_for_the_game(Dial(d));
            (*values)[n].Item2 = s.dials[Dial(d)];
            n++;
        }
        p->ExtraParameters() = values;
    }
    if (!s.line.empty()) p->UserData() = il2::new_string(std::string_view(s.line));
    // Not through the gate: what comes from here is what the gate has decided, or somebody else's.
    return COOP_MUT("hears_itself") ? player->PlaySound(reference_to(s.event), p) : PlaySound::original(player, reference_to(s.event), p);
}

Voice Voices::play(const Sound& s, int number, const Pose& at) {
    ::game::Transform* from = nullptr;
    if (number >= 0) {
        from = speaker(number);
        put(number, at);
    }
    return add(one_of(begin(s, from, at.p)), nullptr);
}

void Voices::step(const Event& event, Vec3 at, float intensity, float pitch) {
    ::game::Audio* player = audio();
    if (!player) return;
    auto* values = il2::new_array<Value>(2);
    (*values)[0].Item1 = name_for_the_game(Dial::Intensity);
    (*values)[0].Item2 = intensity;
    (*values)[1].Item1 = name_for_the_game(Dial::Pitch);
    (*values)[1].Item2 = pitch;
    ::game::SoundParams* p = ::game::SoundParams::New();
    p->WorldPos() = at;
    p->OccludeFromPlayer() = true;
    p->ExtraParameters() = values;
    PlaySound::original(player, reference_to(event), p);
}

// ---- speakers

::game::Transform* Voices::speaker(int number) {
    il2::Handle<::game::Transform>& s = speakers_[size_t(number)];
    if (!s.live()) s = ::game::GameObject::New("coop speaker")->get_transform();
    return s;
}

void Voices::put(int number, const Pose& at) {
    ::game::Transform* s = speakers_[size_t(number)].live();
    if (!s) return;
    if (COOP_MUT("speakers_look_north")) il2::fast::set_position(s, at.p);
    else il2::fast::set_pose(s, at);
}

void Voices::scene_gone() {
    if (COOP_MUT("speakers_outlive_the_scene")) return;
    for (il2::Handle<::game::Transform>& s : speakers_) {
        if (::game::Transform* t = s.live()) il2::destroy(t->get_gameObject());
        s.reset();
    }
}

}  // namespace coop::sound::glue
