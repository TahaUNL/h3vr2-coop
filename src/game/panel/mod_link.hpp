// Between the panel and the mod: gathers what there is to show, and hands on what the player wants.
#pragma once

#include <vector>

#include "game/panel/model.hpp"

namespace coop::mod {
class Mod;
}

namespace coop::panel {

class ModLink final : public Wishes {
public:
    explicit ModLink(mod::Mod& mod) : mod_(mod) {}

    /// Everything that a page can show. While the panel is open.
    Facts facts(double now);
    /// What the model has to know while it is closed.
    Facts state_only() const;

    void host() override;
    void join(const std::string& address) override;
    void leave() override;
    void stop_waiting() override;
    void kick(net::PeerId player) override;
    void search(bool on) override;
    bool rename(const std::string& name) override;
    bool show_own_body(bool on) override;
    bool set_friendly_fire(bool on) override;
    bool set_respawns(run::Respawns respawns) override;
    bool set_mod_alone(bool on) override;
    bool set_score_note(bool on) override;
    bool set_streamer(bool on) override;
    void switch_on(const std::string& feature) override;
    void wait_for_host(bool on) override;
    std::string go_on() override;
    void forget_run() override;

private:
    mod::Mod& mod_;
    std::vector<u32> addresses_;  // of this machine; asking the system for them takes a while
    double ask_again_ = 0;
};

}  // namespace coop::panel
