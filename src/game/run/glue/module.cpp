// The feature "run" as the mod sees it, and what the other features ask about the run. Everything is decided in the
// core that it shares with "scene".
#include "il2/il2.hpp"

#include "game/run/run.hpp"

#include "base/mutation.hpp"
#include "game/run/daily.hpp"
#include "game/run/glue/daily.hpp"
#include "game/run/glue/hooks.hpp"
#include "game/run/run_state.hpp"
#include "game/scene/glue/stage.hpp"
#include "mod/module.hpp"

namespace coop::run {

namespace {

class RunModule final : public mod::Module {
public:
    RunModule() : Module("run") {}
    std::vector<rep::KindRules> rules() const override { return {kRunRules}; }
    void install() override { glue::install_hooks(feature); }
    void session_ended() override { day_page_.give_back(); }
    void scene_leaving() override {
        day_page_.give_back();  // or he has only switched this feature off
        day_page_ = {};
    }
    void update(const mod::Frame&) override {
        if constexpr (!kDayAgain) return;
        const scene::glue::Stage* s = scene::glue::stage();
        if (s == nullptr || !mod::app::is_host() || !s->core.with_others()) return day_page_.give_back();
        const scene::Scene& here = scene::current();
        day_page_.others_are_here(here.kind == scene::Kind::Hub ? here.visit : 0);
    }

private:
    glue::DayPage day_page_;
};

/// "scene" has stopped, or has only just begun again. Where all the others read what the host has said it stands as before.
bool scene_is_out(const scene::glue::Stage& s) { return s.core.run_entity() == rep::kNoEntity; }

}  // namespace

const Run& current() {
    static const Run none;
    return scene::glue::stage() ? scene::glue::stage()->core.run_view() : none;
}

LevelId level_here() { return scene::glue::stage() ? scene::glue::stage()->core.level_here() : LevelId{}; }

const Ended& last_end() {
    static const Ended none;
    return scene::glue::stage() ? scene::glue::stage()->core.last_end() : none;
}

int level_is_for() { return scene::glue::stage() ? scene::glue::stage()->core.level_is_for() : 1; }

const Death& my_death() {
    static Death death;
    death = scene::glue::stage() ? scene::glue::stage()->core.death() : Death{};
    return death;
}

bool watching(rep::PeerId peer) { return scene::glue::stage() && scene::glue::stage()->core.watching(peer); }

rep::EntityId entity() { return scene::glue::stage() ? scene::glue::stage()->core.run_entity() : rep::kNoEntity; }

const Difficulty* difficulty() {
    static Difficulty there;
    const scene::glue::Stage* s = scene::glue::any_stage();
    if (s == nullptr) return nullptr;
    if (mod::app::role() == mod::app::Role::Client && scene_is_out(*s) && !COOP_MUT("difficulty_goes_with_the_feature"))
        if (const auto told = difficulty_of(mod::app::registry())) return &(there = *told);
    return s->core.difficulty();
}

const Rules& rules() {
    static Rules there;
    const scene::glue::Stage* s = scene::glue::any_stage();
    if (s == nullptr) return there;
    if (mod::app::role() == mod::app::Role::None) return s->port.rules;
    if (scene_is_out(*s) && !COOP_MUT("rules_go_with_the_feature"))
        if (const auto told = rules_of(mod::app::registry())) return there = *told;
    return s->core.rules();
}

void set_rules(const Rules& mine) {
    scene::glue::Stage* s = scene::glue::any_stage();
    if (s == nullptr) return;
    s->port.rules = mine;
    s->port.rules.respawns_here = mine.respawns;
}

std::unique_ptr<mod::Module> make_module() { return std::make_unique<RunModule>(); }

}  // namespace coop::run
