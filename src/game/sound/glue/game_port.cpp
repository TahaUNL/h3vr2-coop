// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/FMODUnity/EventReference.hpp"
#include "gen/Footlong.Content.System/ExternalReference_1.hpp"
#include "gen/Footlong/Facility.hpp"
#include "gen/Footlong/IPlayingSound.hpp"
#include "gen/Footlong/MusicController.hpp"
#include "gen/Footlong/Sosig.hpp"
#include "gen/Footlong/SosigBrain.hpp"
#include "gen/Footlong/SoundState.hpp"
#include "gen/Footlong/SosigVoice.hpp"
#include "gen/Footlong/SosigVoiceLine.hpp"
#include "gen/Footlong/SosigVoice_Line.hpp"
#include "gen/I2.Runtime/LocalizationManager.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "il2/il2.hpp"

#include "game/sound/glue/game_port.hpp"

#include "base/mutation.hpp"
#include "game/bodies/bodies.hpp"
#include "game/enemies/enemies.hpp"
#include "game/content.hpp"
#include "game/items/items.hpp"
#include "game/local_player.hpp"
#include "game/schema.hpp"
#include "game/sound/glue/origins.hpp"
#include "game/stores/stores.hpp"
#include "mod/module.hpp"
#include "mod/session.hpp"
#include "rep/replicator.hpp"

namespace coop::sound::glue {

namespace app = mod::app;

namespace {
bool alone() { return app::role() == app::Role::None; }
}  // namespace

// ---- the registry

rep::PeerId GamePort::self() const { return app::self(); }
double GamePort::host_time() const { return alone() ? 0 : app::registry().host_time(); }
double GamePort::playback(rep::PeerId p) const { return alone() ? 0 : app::registry().playback(p).time; }

bool GamePort::in_world(rep::PeerId p) const {
    if (alone()) return false;
    return p == app::self() ? app::in_world() : app::registry().phase(p) == rep::PeerPhase::InWorld;
}

rep::PeerId GamePort::owner(rep::EntityId id) const {
    const rep::Entity* e = alone() ? nullptr : app::registry().find(id);
    return e ? e->owner : rep::kNoPeer;
}

bool GamePort::is_player(rep::EntityId id) const {
    const rep::Entity* e = alone() ? nullptr : app::registry().find(id);
    return e && e->kind == game::kPlayer;
}

bool GamePort::send(rep::EventKind kind, Bytes bytes, rep::Audience to, rep::Delivery how) {
    // The last words of this feature when it is switched off: it has no role any more, but the session is still there.
    return (!alone() || (mod::session::in_a_game() && !COOP_MUT("last_words_are_lost"))) && app::registry().send_event(rep::kNoEntity, kind, bytes, to, how);
}

// ---- what sounds come from, and where things are

Source GamePort::what_is(Object o) {
    if (o == kCaller) return caller.value_or(Source{});
    Source s;
    guard(feature_, "what a sound comes from", [&] { s = origins::of(transform_of(o)); });
    if (s.is == Source::Is::Unknown && flies_home && !COOP_MUT("a_cloud_is_nobodys")) {
        if (flies_home->is == Source::Is::Own) s.is = Source::Is::Own;
        s.entity = flies_home->entity, s.store = flies_home->store;
    }
    s.cry = cries;
    return s;
}

Nearby GamePort::around(Vec3 at, float reach) {
    Nearby near;
    guard(feature_, "what is near a sound", [&] { near = origins::around(at, reach); });
    return near;
}

bool GamePort::ears(rep::PeerId p, Vec3& out) {
    if (p == app::self()) {
        const local::Player& me = local::player();
        out = me.eyes.p;
        return me.there;
    }
    const bodies::RemotePlayer* him = bodies::other(p);
    if (!him || !him->shown) return false;
    out = him->eyes.p;
    return true;
}

bool GamePort::where(rep::EntityId id, int part, Pose& out) { return app::pose_of(id, part, out); }

bool speaks(::game::SosigBrain* brain) {
    ::game::IPlayingSound* sound = brain->speakingSound();
    return sound && sound->get_State() == ::game::SoundState::Playing;
}

namespace {
::game::SosigBrain* brain_of(rep::EntityId id) {
    ::game::Sosig* he = enemies::own_person(id);
    ::game::SosigBrain* brain = il2::alive(he) ? he->brain().get() : nullptr;
    return il2::alive(brain) ? brain : nullptr;
}
}  // namespace

Person GamePort::person(rep::EntityId id) {
    Person he = Person::Nobody;
    guard(feature_, "with whom somebody speaks", [&] {
        if (enemies::unseen(id)) he = Person::Absent;
        else if (::game::SosigBrain* brain = brain_of(id); brain && speaks(brain)) he = Person::Speaks;
    });
    return he;
}

bool GamePort::of_a_shut_store(const Sound& s) {
    bool is = false;
    guard(feature_, "whether a sound comes out of a shut store", [&] { is = s.from != rep::kNoEntity ? items::unseen(s.from) : s.store != 0 && stores::shut(s.store); });
    return is;
}

void GamePort::hush(rep::EntityId id) {
    ::game::SosigBrain* brain = brain_of(id);
    if (!brain) return;
    brain->StopSpeaking();
    brain->speakingSound() = nullptr;  // for the game a sound that has been stopped plays until its next frame
}

void GamePort::running(const Table& table, std::vector<std::pair<Made, Voice>>& out) {
    guard(feature_, "sounds that go on already", [&] { voices.running(table, out); });
}

// ---- voices

/// As SosigBrain.Speak asks for it. All figures of the game that speak have this one voice.
bool GamePort::cry(bool dying, Sound& out) {
    auto* voice = content::asset<::game::SosigVoice>("extref://footlong.base/SosigVoice/DefaultVoice");
    if (!il2::alive(voice)) return false;
    ::game::ExternalReference_1<::game::SosigVoiceLine*> reference = voice->GetLine(dying ? ::game::SosigVoice_Line::Death : ::game::SosigVoice_Line::Pain);
    ::game::SosigVoiceLine* line = nullptr;
    if (!reference.TryGetAsset(line) || !il2::alive(line)) return false;
    il2::String* key = line->GetRandom();
    if (!key) return false;
    out.event = event_of(line->eventRef());
    out.line = il2::to_utf8(::game::LocalizationManager::GetTranslation(key, true, 0, true, false, nullptr, "VOToken", true));
    out.urgent = line->highPriority();
    return out.event && !out.line.empty();
}

// ---- music

void GamePort::raise_music() {
    ::game::Facility* level = ::game::Facility::_instance();
    ::game::MusicController* music = il2::alive(level) ? level->musicController().get() : nullptr;
    // The numbers of Facility.OnEventTracked for an enemy who begins to fight with the player.
    if (il2::alive(music)) music->AddEnvelope(0.3f, 0.2f, 2, 5, 5, 5);
}

}  // namespace coop::sound::glue
