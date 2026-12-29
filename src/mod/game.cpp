#include "mod/game.hpp"

#include "rep/session_link.hpp"

namespace coop::mod {

namespace {

class RealGame final : public Game {
public:
    RealGame(net::Session& session, rep::Listener& listener, std::span<const rep::KindRules> rules)
        : link_(session), registry_(rep::Replicator::create(link_, listener, rules)) {}

    void receive(double now) override { registry_->receive(now); }  // and through the link the session
    void flush(double now) override { registry_->flush(now); }
    net::SessionListener& listener() override { return link_; }
    rep::Replicator& registry() override { return *registry_; }

private:
    rep::SessionLink link_;
    std::unique_ptr<rep::Replicator> registry_;
};

}  // namespace

std::unique_ptr<Game> make_game(net::Session& session, rep::Listener& listener, std::span<const rep::KindRules> rules) {
    return std::make_unique<RealGame>(session, listener, rules);
}

}  // namespace coop::mod
