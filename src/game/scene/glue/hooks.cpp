// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong.Content.Definitions/SceneDef.hpp"
#include "gen/Footlong.Content.System/ExternalReference_1.hpp"
#include "gen/Footlong/Audio.hpp"
#include "gen/Footlong/FLSceneManager.hpp"
#include "gen/Footlong/Facility_WaitAndSpawnPlayer_d39.hpp"
#include "gen/Footlong/Player.hpp"
#include "gen/Footlong/SandboxPanel.hpp"
#include "gen/Footlong/SavedPlayerState.hpp"
#include "gen/Footlong/SceneTransitionPlayerState.hpp"
#include "gen/Footlong/SingleDestinationPanel.hpp"
#include "gen/Footlong/SosigExtruder.hpp"
#include "gen/Footlong/SosigExtruder_SosigOrder.hpp"
#include "gen/Footlong/SosigGrinder.hpp"
#include "gen/Footlong/TimeManager.hpp"
#include "gen/Footlong/TrappedNPC.hpp"
#include "gen/Footlong/WristMenuScenePage.hpp"
#include "gen/UnityEngine.CoreModule/SceneManager.hpp"
#include "il2/il2.hpp"

#include "game/scene/glue/hooks.hpp"

#include <string>

#include "base/log.hpp"
#include "game/ranges/ranges.hpp"
#include "game/scene/glue/stage.hpp"
#include "mod/module.hpp"

namespace coop::scene::glue {

namespace app = mod::app;
using il2::Flow;
using il2::Hook;
using ::game::SosigExtruder;
using ::game::SosigGrinder;

namespace {

void install_travel(Feature& feature) {
    // Everything that changes the scene comes through here, but for the reload after a death.
    using Travel = ::game::FLSceneManager::M::SceneTransitionAsync_SceneDef_SceneTransitionPlayerState_Boolean;
    Hook<Travel>::before(feature, [](::game::SceneDef*& scene, ::game::SceneTransitionPlayerState& keep, bool& health, Flow<::game::Awaitable*>& flow) {
        Stage* s = stage();
        if (s == nullptr || !il2::alive(scene)) return;
        const std::string ref = il2::to_utf8(scene->RefId()._refId);
        if (!s->core.on_travel(ref, Keep(u8(keep)), health)) {
            COOP_INFO("scene: %s was refused", ref.c_str());
            return flow.skip(nullptr);  // for every caller: nothing is loading
        }
        COOP_INFO("scene: the game goes to %s (things %d, health %d)", ref.c_str(), int(keep), int(health));
        if (app::works("ranges")) ranges::before_leaving_scene();
    });
    Hook<::game::SceneManager::M::LoadScene_String>::before(feature, [](il2::String*&, Flow<void>& flow) {
        Stage* s = stage();
        if (s == nullptr || s->core.on_raw_load()) return;
        ::game::Player::_wasDeathSceneTransition() = false;  // the next scene would tell him that he has died
        flow.skip();
    });
}

void install_saves(Feature& feature) {
    Hook<::game::Player::M::SaveState>::before(feature, [](::game::Player*, bool&, Flow<::game::SavedPlayerState*>& flow) {
        Stage* s = stage();
        if (auto* state = s ? s->port.state_to_save() : nullptr) flow.skip(state);
    });
}

void install_terminals(Feature& feature) {
    // Where he presses: later the panel waits for a grinder that never comes, and stays dead.
    const auto may = [] { return stage() == nullptr || stage()->core.on_panel(); };
    Hook<::game::SandboxPanel::M::GoToDestination>::before(feature, [may](::game::SandboxPanel*, Flow<void>& flow) {
        if (!may()) flow.skip();
    });
    Hook<::game::SingleDestinationPanel::M::GoToDestination>::before(feature, [may](::game::SingleDestinationPanel*, Flow<void>& flow) {
        if (!may()) flow.skip();
    });
    Hook<::game::WristMenuScenePage::M::Btn_ReturnToHub>::before(feature, [may](::game::WristMenuScenePage*, Flow<void>& flow) {
        if (!may()) flow.skip();
    });
    Hook<SosigGrinder::M::GrindPlayer>::before(feature, [](SosigGrinder* grinder, Flow<void>& flow) {
        Stage* s = stage();
        if (s == nullptr || facility()) return;  // the exits of a level: run/glue/hooks.cpp
        if (app::role() != app::Role::None && (!grinder->sceneToLoad()._refId || grinder->sceneToLoad()._refId->size() == 0)) {
            // "Coming soon". The game would leave everybody in the dark there.
            s->port.say("Co-op", "This way leads nowhere yet.");
            return flow.skip();
        }
        if (!s->core.on_terminal()) flow.skip();
    });
    Hook<SosigGrinder::M::GrindPlayer>::after(feature, [](SosigGrinder* grinder, bool ran) {
        Stage* s = stage();
        if (s == nullptr || !ran) return;
        s->machines.used(grinder);
        s->body.ground();
    });
}

void install_tubes(Feature& feature) {
    // The game does it for his own arrival, and in a level when he has fallen into a pit. Never the function around it:
    // it gives him his things back too.
    Hook<SosigExtruder::M::ExtrudePlayer>::before(feature, [](SosigExtruder*& tube, Flow<void>& flow) {
        Stage* s = stage();
        if (s == nullptr) return;
        s->look();
        s->machines.stock_wants(tube);
        switch (s->core.on_tube()) {
            case Arrival::Tube::Stock: break;
            case Arrival::Tube::Mine:
                if (SosigExtruder* mine = s->machines.tube_at(s->core.tube_place().exit)) tube = mine;
                break;
            case Arrival::Tube::Wait:
            case Arrival::Tube::None:
                s->body.hold();
                flow.skip();
                break;
        }
    });
    Hook<SosigExtruder::M::ExtrudePlayer>::after(feature, [](SosigExtruder*& tube, bool ran) {
        if (Stage* s = stage(); s && ran) s->machines.used(tube);
    });
    // The tube takes no enemy while my own player is in it. Of somebody else who is in it on his machine it knows nothing.
    Hook<SosigExtruder::M::StartExtrudingSosig>::before(feature, [](SosigExtruder* tube, ::game::SosigExtruder_SosigOrder& order, Flow<void>& flow) {
        Stage* s = stage();
        if (s && s->core.tube_is_promised() && s->machines.keep_waiting(tube, order)) flow.skip();
    });
    // The coroutine that puts him into a level looks once per frame whether it is done. It is told to look again.
    using Step = ::game::Facility_WaitAndSpawnPlayer_d39;
    Hook<Step::M::MoveNext>::before(feature, [](Step* step, Flow<bool>& flow) {
        Stage* s = stage();
        if (s == nullptr || step->_1_state() != 1 || Watch::level() != LevelState::Built) return;
        s->look();
        if (!s->core.holds_spawn()) return;
        step->_2_current() = nullptr;
        flow.skip(true);
    });
}

void install_people(Feature& feature) {
    // The door of his cell, a talk, the common word of the world: all of them end here. Here and not in "run", because whom a run has freed has to be known in
    // every session.
    Hook<::game::TrappedNPC::M::SetFree>::before(feature, [](::game::TrappedNPC* one, Flow<void>&) {
        if (Stage* s = stage(); s && !one->hasSetFree()) s->core.is_free(il2::to_utf8(one->flag()._refId));
    });
}

void install_time(Feature& feature) {
    Hook<::game::TimeManager::M::StartSlowdown_Single_Single_Single_Single>::before(
        feature, [](::game::TimeManager*, float& speed, float& duration, float& ease_in, float& ease_out, Flow<void>& flow) {
            Stage* s = stage();
            if (s && !s->core.on_slow_motion(speed, duration, ease_in, ease_out)) flow.skip();
        });
    // Both hang on the event of the pause menu, which itself works as always.
    Hook<::game::TimeManager::M::Pause>::before(feature, [](::game::TimeManager*, Flow<void>& flow) {
        if (stage() && !stage()->core.stops_time()) flow.skip();
    });
    Hook<::game::Audio::M::PauseAllSounds>::before(feature, [](::game::Audio*, Flow<void>& flow) {
        if (stage() && !stage()->core.stops_time()) flow.skip();
    });
}

}  // namespace

void install_hooks(Feature& feature) {
    install_travel(feature);
    install_saves(feature);
    install_terminals(feature);
    install_tubes(feature);
    install_people(feature);
    install_time(feature);
    any_stage()->ghost.install(feature);
}

}  // namespace coop::scene::glue
