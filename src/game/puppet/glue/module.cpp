#include "gen/Footlong/Settings.hpp"
#include "gen/Footlong/SettingsSO_Setting.hpp"
#include "gen/Footlong/SosigBody.hpp"
#include "gen/Footlong/SosigBody_EBodyState.hpp"
#include "gen/Footlong/SosigBody_GoreMode.hpp"

#include "game/puppet/glue/common.hpp"

#include "game/puppet/glue/access.hpp"
#include "game/puppet/glue/limp.hpp"
#include "game/puppet/glue/passive.hpp"

#include "base/mutation.hpp"
#include "mod/module.hpp"

namespace coop::puppet {

namespace {

/// What the player has chosen for wounds and blood; -1: there are no settings yet.
int gore() {
    auto* settings = glue::standing<::game::Settings>();
    ::game::SettingsSO_Setting* chosen = settings && settings->settings() ? settings->GetSetting("gore") : nullptr;
    return chosen ? int(chosen->goreModeValue()) : -1;
}

class PuppetModule final : public mod::Module {
public:
    PuppetModule() : Module("puppets") { g_module = this; }
    ~PuppetModule() override { g_module = nullptr; }

    void install() override {
        glue::install_guards(feature);
        il2::Hook<::game::SosigBody::M::SetBodyState>::after(glue::g_limp, [this](::game::SosigBody* body, ::game::SosigBody_EBodyState&, bool) {
            if (feature.on() && mod::app::role() != mod::app::Role::None) limp_.falls(body);
        });
    }

    void session_started() override {
        glue::g_limp.set_on(true);
        guard(glue::g_limp, "who is limp", [&] { limp_.find(); });
    }
    void session_ended() override { limp_.give_back(); }

    /// Whatever still stands goes. When the scene goes that is nothing any more; but when only this feature stops, its hooks let everything through from now on, and the game would hurt them.
    void scene_leaving() override {
        limp_.give_back();
        if (COOP_MUT("switched_off_they_stay")) return;
        // Those who are lent go on living, and whoever has borrowed them knows how.
        glue::g_crowd.each([](Puppet& p) {
            if (p.gone() || !p.lent()) return;
            glue::try_to("give somebody back", [&] { Puppet::Impl::of(p).ended(); });
            p.give_back();
        });
        glue::g_crowd.each([](Puppet& p) {
            if (p.gone()) return;
            Puppet::Impl& me = Puppet::Impl::of(p);
            glue::try_to("remove a puppet", [&] { me.vanish(); });
            me.taken_away = !COOP_MUT("nobody_knows_who_took_them");
        });
    }

    bool rest() override {
        glue::clear_the_bedroom();
        return true;
    }

    void update(const mod::Frame& frame) override {
        limp_.look();
        if (glue::g_crowd.size() == 0) return;
        // The game tells its sosigs, but only those whose Start has run.
        bool other_gore = false;
        if (frame.now >= next_look_ && !COOP_MUT("gore_is_for_ever")) {
            next_look_ = frame.now + 1;
            guard(glue::g_effects, "settings", [&] {
                const int before = std::exchange(gore_, gore());
                other_gore = before >= 0 && gore_ != before;
            });
        }
        glue::g_crowd.each([&](Puppet& p) {
            Puppet::Impl& me = Puppet::Impl::of(p);
            if (me.lent) {
                guard(glue::g_effects, "blood of somebody", [&] { me.lent->tick(frame.dt); });
                return;
            }
            if (!me.clone.built() || me.clone.gone()) return;
            // What goes wrong with one of them is no reason to have none.
            guard(glue::g_effects, "blood and corpses", [&] {
                if (other_gore) {
                    me.blood.stop(me.clone.body());
                    me.clone.effects();
                }
                me.clone.tick();
                me.blood.tick(me.clone.body(), frame.dt);
            });
        });
    }

    void late(const mod::Frame&) override { glue::g_crowd.hits.publish(); }

    void numbers(std::string& line) override {
        line += "puppets " + std::to_string(glue::g_crowd.size());
        if (limp_.size()) line += ", limp " + std::to_string(limp_.size());
    }

    static inline PuppetModule* g_module = nullptr;

private:
    double next_look_ = 0;
    int gore_ = -1;
    glue::Limp limp_;
};

}  // namespace

namespace glue {

Feature& puppets() {
    static Feature stand_in{"puppets"};
    return PuppetModule::g_module ? PuppetModule::g_module->feature : stand_in;
}

}  // namespace glue

std::unique_ptr<mod::Module> make_module() { return std::make_unique<PuppetModule>(); }

}  // namespace coop::puppet
